#include "../common/example_runtime_options.h"
#include <cmath>
#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/gaussian_asset.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/post_processing.h>
#include <leisure/scene/gaussian_splat_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>
#include <string_view>

using namespace leisure;

int main(int argc, char **argv) {
  SetLogLevel(LogLevel::Info);
  bool synthetic = false;
  bool no_ui = false, sh0 = false, linear = false, post_enabled = false,
       split = false, orbit = false, walk = false, proxy = false,
       offscreen = false, validate_lifecycle = false, instances = false;
  int camera_index = 0;
  bool fullscreen = false, uncapped = false;
  uint32_t width = 1200, height = 800;
  std::string asset = "game://gaussian_splatting/bonsai.ply";
  for (int i = 1; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (arg == "--fullscreen")
      fullscreen = true;
    if (arg == "--uncapped")
      uncapped = true;
    if (arg.starts_with("--width=") || arg.starts_with("--height=")) {
      const bool is_width = arg.starts_with("--width=");
      uint64_t size = 0;
      if (!examples::detail::ParseUnsigned(
              std::string(arg.substr(is_width ? 8 : 9)), &size) ||
          size == 0 || size > 16384) {
        LOG_ERROR("Window dimensions must be between 1 and 16384: {}", arg);
        return 1;
      }
      (is_width ? width : height) = uint32_t(size);
    }
    if (arg == "--synthetic")
      synthetic = true;
    if (arg == "--validate-lifecycle") {
      synthetic = true;
      validate_lifecycle = true;
    }
    if (arg == "--no-ui")
      no_ui = true;
    if (arg == "--sh0")
      sh0 = true;
    if (arg == "--linear")
      linear = true;
    if (arg == "--post") {
      post_enabled = true;
      linear = true;
    }
    if (arg == "--split")
      split = true;
    if (arg == "--orbit")
      orbit = true;
    if (arg == "--walk")
      walk = true;
    if (arg == "--proxy")
      proxy = true;
    if (arg == "--offscreen")
      offscreen = true;
    if (arg == "--instances")
      instances = true;
    if (arg == "--camera=1")
      camera_index = 1;
    if (arg == "--camera=2")
      camera_index = 2;
    if (arg.starts_with("--asset="))
      asset = std::string(arg.substr(8));
  }
  auto options = examples::ParseExampleRuntimeOptions(argc, argv);
  if (!options.valid) {
    LOG_ERROR("{}", options.error_message);
    return 1;
  }
  examples::ExampleRuntime runtime(std::move(options));
  EngineConfig config;
  config.application_name = "Gaussian Splatting";
  config.window_title = "Leisure Engine | 3DGS Bonsai";
  config.window_width = width;
  config.window_height = height;
  config.window_mode = fullscreen ? WindowMode::BorderlessFullscreen
                                  : WindowMode::Windowed;
  if (uncapped)
    config.presentation_policy = PresentationPolicy::UncappedAllowTearing;
  // Prefer the discrete GPU on hybrid laptops. Explicit shared CLI overrides
  // are applied below, so integrated-GPU regression runs remain available.
  config.graphics_adapter_preference = RHIAdapterPreference::HighPerformance;
  config.enable_performance_stats = true;
  config.enable_tool_ui = true;
  config.performance_stats.enable_gpu_timestamps = true;
  config.performance_stats.enable_memory_snapshots = true;
  config.enable_physics = walk;
  if (no_ui) {
    config.performance_stats.show_overlay = false;
    config.enable_tool_ui = false;
  }
  examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config))
    return 1;
  const std::string device_name = engine.GetRenderer()->GetDeviceName();
  LOG_INFO("3DGS GPU: {} ({}x{})", device_name,
           engine.GetRenderer()->GetRenderWidth(),
           engine.GetRenderer()->GetRenderHeight());
  GaussianHandle handle;
  GaussianAssetData synthetic_data;
  if (synthetic) {
    auto &data = synthetic_data;
    data.geometry = {{Vec4(-0.4f, 0, -3, 0.9f), Vec4(0.09f, 0.04f, 0, 0.04f),
                      Vec4(0, 0.01f, 0, 0)},
                     {Vec4(0.3f, 0, -3.2f, 0.9f), Vec4(0.04f, -0.01f, 0, 0.1f),
                      Vec4(0, 0.01f, 0, 0)}};
    constexpr float sh = 0.2820947918f;
    data.sh = {(1 - 0.5f) / sh, -0.5f / sh, -0.5f / sh,      0,
               -0.5f / sh,      -0.5f / sh, (1 - 0.5f) / sh, 0};
    handle = engine.GetRenderer()->CreateGaussianAsset(data);
  } else {
    GaussianImportSettings settings;
    // Pinned Bonsai alignment: camera coordinates become Leisure's +Y/-Z.
    // R is source world-to-camera, with rows supplied by
    // alignment.runtime.json.
    Mat3 r;
    r[0] = Vec3(0.456920534f, -0.239306228f, 0.856712411f);
    r[1] = Vec3(0.639268406f, 0.758052078f, -0.129201207f);
    r[2] = Vec3(-0.618513970f, 0.606703862f, 0.499350471f);
    Mat3 flip(1);
    flip[1][1] = -1;
    flip[2][2] = -1;
    settings.source_to_engine_basis = flip * r;
    settings.unit_scale = 4.449707251f;
    settings.translation =
        flip * (r * Vec3(0.069458107f, 0.066803196f, 0.054623551f) +
                Vec3(0.250633473f, -2.215300334f, 3.591139529f));
    if (asset != "game://gaussian_splatting/bonsai.ply")
      settings = {};
    std::string error;
    handle =
        engine.GetRenderAssets()->LoadGaussianAsset(asset, settings, &error);
    if (!handle.IsValid()) {
      LOG_ERROR("{}", error);
      if (asset == "game://gaussian_splatting/bonsai.ply") {
        const auto destination = engine.GetResourceManager()
                                     ->Locate(asset).physical_path.generic_u8string();
#ifdef _WIN32
        constexpr std::string_view python_command = "py -3";
#else
        constexpr std::string_view python_command = "python3";
#endif
        LOG_ERROR("Run from the repository/package: {} "
                  "tools/fetch_gaussian_bonsai.py --output \"{}\"\n"
                  "Or use --synthetic for the built-in two-splat check.",
                  python_command,
                  std::string(destination.begin(), destination.end()));
      }
      return 1;
    }
  }
  if (!handle.IsValid())
    return 1;
  auto *scene = engine.GetScene();
  scene->SetClearColor(Vec4(0.015f, 0.015f, 0.015f, 1));
  GaussianRenderSettings quality;
  bool reference_color = !linear, sorting = true, sh3 = !sh0;
  quality.color_mode = reference_color ? GaussianColorMode::ReferenceEncoded
                                       : GaussianColorMode::EngineLinear;
  quality.max_sh_degree = sh3 ? 3 : 0;
  scene->SetGaussianSettings(quality);
  auto *node = scene->CreateNodeForSetup("Bonsai Gaussian asset");
  auto *gaussian = node->AddComponent<GaussianSplatComponent>(handle);
  if (instances && !validate_lifecycle) {
    auto *second = scene->CreateNodeForSetup("Shared Gaussian instance");
    second->AddComponent<GaussianSplatComponent>(handle);
    second->GetTransform().SetPosition(Vec3(.15f, .25f, -.2f));
  }
  SceneNode *proxy_node = nullptr;
  if (proxy) {
    auto shader = engine.GetRenderAssets()->LoadShader(
        "game://common/shaders/blinn_phong.leshader");
    Material material;
    material.SetShader(shader);
    auto mesh =
        engine.GetRenderAssets()->CreateProceduralMesh(PrimitiveMeshType::Cube);
    proxy_node = scene->CreateNodeForSetup("Opaque depth proxy");
    auto *mr = proxy_node->AddComponent<MeshRenderer>();
    mr->SetMesh(mesh);
    mr->SetMaterialHandle(
        engine.GetRenderAssets()->CreateMaterialHandle(material));
    proxy_node->GetTransform().SetPosition(Vec3(-0.4f, -0.3f, -2.6f));
    proxy_node->GetTransform().SetScale(Vec3(0.5f));
  }
  PostProcessing post;
  if (!post.Initialize(engine.GetRenderer()))
    return 1;
  post.SetEnabled(post_enabled);
  post.DepthOfField().enabled = false;
  engine.GetRenderer()->SetPostProcessing(&post);
  Camera::Config camera_config;
  camera_config.position = Vec3(0);
  camera_config.fov = Radians(35.74f);
  camera_config.near_plane = 0.05f;
  camera_config.far_plane = 200.0f;
  Camera camera(camera_config);
  camera.LookAt(Vec3(0, 0, -3.6f));
  scene->SetActiveCamera(&camera);
  CameraController::Config controller_config;
  controller_config.mode = CameraControlMode::Orbit;
  if (walk) {
    controller_config.mode = CameraControlMode::FirstPerson;
    controller_config.enable_movement = false;
  }
  controller_config.move_speed = 2;
  controller_config.min_distance = 0.1f;
  auto *controller =
      scene->CreateNodeForSetup("Camera")->AddScript<CameraController>(
          &camera, engine.GetInputSystem(), controller_config);
  camera.SetPosition(Vec3(0));
  camera.LookAt(Vec3(0, 0, -3.6f));
  controller->SynchronizeOrbitPose(&camera, Vec3(0, 0, -3.6f));
  const Vec3 preset_positions[3] = {Vec3(0), Vec3(-0.8f, 0.25f, 0.1f),
                                    Vec3(0.8f, 0.4f, -0.2f)};
  camera.SetPosition(preset_positions[camera_index]);
  camera.LookAt(Vec3(0, 0, -3.6f));
  controller->SynchronizeOrbitPose(&camera, Vec3(0, 0, -3.6f));
  std::unique_ptr<PhysicsCharacterController> character;
  if (walk) {
    PhysicsBodyDesc floor;
    floor.shape = PhysicsShape::Box(Vec3(8, 0.1f, 8));
    floor.motion_type = PhysicsMotionType::Static;
    floor.transform.position = Vec3(0, -1.7f, -3);
    engine.GetPhysicsWorld()->CreateBody(floor);
    PhysicsBodyDesc table = floor;
    table.shape = PhysicsShape::Box(Vec3(0.9f, 0.7f, 0.8f));
    table.transform.position = Vec3(0, -0.9f, -3.6f);
    engine.GetPhysicsWorld()->CreateBody(table);
    CharacterControllerDesc desc;
    desc.position = Vec3(0, -1.6f, 0);
    desc.move_speed = 1.5f;
    character = engine.GetPhysicsWorld()->CreateCharacterController(desc);
    if (!character)
      return 1;
  }
  bool visible = true;
  RenderTextureDesc offscreen_color_desc;
  offscreen_color_desc.width = 600;
  offscreen_color_desc.height = 400;
  offscreen_color_desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  auto offscreen_depth_desc = offscreen_color_desc;
  offscreen_depth_desc.format = RHIFormat::D32_SFLOAT;
  TextureHandle offscreen_color, offscreen_depth;
  if (offscreen) {
    offscreen_color =
        engine.GetRenderer()->CreateRenderTexture(offscreen_color_desc);
    offscreen_depth =
        engine.GetRenderer()->CreateRenderTexture(offscreen_depth_desc);
    if (!offscreen_color.IsValid() || !offscreen_depth.IsValid())
      return 1;
  }
  ApplicationCallbacks callbacks;
  callbacks.on_tool_ui = [&](ToolUI &ui) {
    if (no_ui)
      return;
    if (ui.BeginWindow("3D Gaussian Splatting")) {
      ui.Text(synthetic ? "Synthetic overlap / anisotropic projection"
                        : "Mip-NeRF 360 / Bonsai");
      ui.Text("GPU projection + SH0-3 + stable radix sort");
      ui.Text("GPU: " + device_name);
      ui.Text("Render size: " +
              std::to_string(engine.GetRenderer()->GetRenderWidth()) + " x " +
              std::to_string(engine.GetRenderer()->GetRenderHeight()));
      ui.Text("Drag to orbit; wheel to zoom; WASD/QE to pan");
      if (ui.Checkbox("Visible", &visible))
        node->SetVisible(visible);
      ui.Checkbox("Reference encoded color", &reference_color);
      ui.Checkbox("Stable GPU sorting", &sorting);
      ui.Checkbox("View dependent SH3", &sh3);
      if (ui.Checkbox("Bloom / tone mapping", &post_enabled)) {
        post.SetEnabled(post_enabled);
        if (post_enabled)
          reference_color = false;
      }
      ui.Checkbox("Split views", &split);
      ui.Checkbox("Orbit animation", &orbit);
      quality.color_mode = reference_color ? GaussianColorMode::ReferenceEncoded
                                           : GaussianColorMode::EngineLinear;
      quality.sort = sorting;
      quality.max_sh_degree = sh3 ? 3 : 0;
      scene->SetGaussianSettings(quality);
      if (ui.Button("Reference camera")) {
        camera.SetPosition(Vec3(0));
        camera.LookAt(Vec3(0, 0, -3.6f));
        controller->SynchronizeOrbitPose(&camera, Vec3(0, 0, -3.6f));
      }
      ui.Text("Baked lighting; center-depth mesh intersection approximation");
      if (walk)
        ui.Text(
            "WASD: walk; space: jump. Authored floor/table collision proxies.");
      if (offscreen)
        ui.Image(offscreen_color, 300, 200);
    }
    ui.EndWindow();
  };
  callbacks.on_render_graph = [&](RenderGraph &graph,
                                  const RenderFrameData &frame) {
    if (!offscreen)
      return;
    Camera capture_camera(camera);
    capture_camera.SetAspectRatio(600.0f / 400.0f);
    auto view = capture_camera.CreateRenderView();
    view.viewport = {};
    RenderFrameData capture = frame;
    capture.views = {view};
    capture.gaussian_settings.color_mode = GaussianColorMode::EngineLinear;
    RenderGraphTextureView color_view{.imported_texture = offscreen_color};
    RenderGraphTextureView depth_view{.imported_texture = offscreen_depth};
    struct Data {
      RenderGraphTextureView color, depth;
    };
    const auto opaque = graph.AddPass<Data>(
        "Offscreen Opaque",
        [=](RenderGraphPassBuilder &b, Data &d) {
          d.color = b.WriteColor(color_view,
                                 RenderGraphAttachmentOps::ClearColorStore(
                                     0.015f, 0.015f, 0.015f, 1));
          d.depth = b.WriteDepth(depth_view,
                                 RenderGraphAttachmentOps::ClearDepthStore(1));
        },
        [=, &engine](const Data &d, const RenderGraphContext &c) {
          SceneRenderPassDesc p;
          p.color_target = c.ResolveTexture(d.color);
          p.depth_target = c.ResolveTexture(d.depth);
          p.SetRenderView(view);
          p.queue_filter = SceneRenderQueueFilter::Opaque;
          p.color_attachment_ops = RenderGraphAttachmentOps::ClearColorStore(
              0.015f, 0.015f, 0.015f, 1);
          p.depth_attachment_ops = RenderGraphAttachmentOps::ClearDepthStore(1);
          return engine.GetRenderer()->RenderScenePass(c.command_buffer,
                                                       c.image_index, p);
        });
    auto result = engine.GetRenderer()->AddGaussianSplatPasses(
        graph, 0, capture, {.color_hdr = opaque.color, .depth = opaque.depth},
        600, 400);
    graph.ExportTexture(result.color_hdr);
  };
  float elapsed = 0;
  uint32_t frame_number = 0;
  bool lifecycle_failed = false;
  callbacks.on_update = [&](float dt) {
    ++frame_number;
    if (validate_lifecycle) {
      if (frame_number == 5)
        node->SetVisible(false);
      if (frame_number == 8)
        node->SetVisible(true);
      if (frame_number == 12) {
        scene->RemoveNode(node);
        node = scene->CreateNodeForSetup("Recreated Gaussian node");
        gaussian = node->AddComponent<GaussianSplatComponent>(handle);
      }
      if (frame_number == 20) {
        gaussian->SetAsset({});
        const auto stale = handle;
        engine.GetRenderer()->DestroyGaussianAsset(stale);
        handle = engine.GetRenderer()->CreateGaussianAsset(synthetic_data);
        if (!handle.IsValid() || handle == stale) {
          lifecycle_failed = true;
          engine.RequestShutdown();
        }
        engine.GetRenderer()->DestroyGaussianAsset(
            stale); // Must not destroy replacement.
        gaussian->SetAsset(handle);
      }
      if (frame_number == 30 || frame_number == 40) {
        auto bounds = engine.GetWindow()->GetBounds();
        if (bounds) {
          bounds->width = frame_number == 30 ? 900 : 1200;
          bounds->height = frame_number == 30 ? 600 : 800;
          lifecycle_failed |= !engine.GetWindow()->SetBounds(*bounds);
        }
      }
      if (frame_number == 45)
        engine.GetRenderer()->SetMultithreadedRenderingEnabled(true);
      if (frame_number == 55)
        engine.GetRenderer()->SetMultithreadedRenderingEnabled(false);
    }
    elapsed += runtime.DeltaTime(dt);
    if (orbit && !walk) {
      camera.SetPosition(Vec3(std::sin(elapsed * 0.25f) * 1.2f, 0.15f,
                              std::cos(elapsed * 0.25f) * 0.4f));
      camera.LookAt(Vec3(0, 0, -3.6f));
      controller->SynchronizeOrbitPose(&camera, Vec3(0, 0, -3.6f));
    }
    if (character) {
      auto *keys = engine.GetInputSystem()->GetKeyboard();
      Vec3 move(0);
      const Mat4 inverse_view = glm::inverse(camera.GetViewMatrix());
      if (keys->IsKeyDown(KeyCode::W))
        move -= Vec3(inverse_view[2]);
      if (keys->IsKeyDown(KeyCode::S))
        move += Vec3(inverse_view[2]);
      if (keys->IsKeyDown(KeyCode::D))
        move += Vec3(inverse_view[0]);
      if (keys->IsKeyDown(KeyCode::A))
        move -= Vec3(inverse_view[0]);
      move.y = 0;
      character->SetMoveDirection(move);
      if (keys->WasKeyPressedThisFrame(KeyCode::Space))
        character->Jump();
      camera.SetPosition(character->GetPosition() + Vec3(0, 1.6f, 0));
    }
    scene->SetAutoRenderViewEnabled(!split);
    if (split) {
      camera.SetAspectRatio(float(engine.GetRenderer()->GetRenderWidth()) /
                            engine.GetRenderer()->GetRenderHeight() * 0.5f);
      auto a = camera.CreateRenderView();
      a.viewport = {0, 0, 0.5f, 1};
      auto b = a;
      b.viewport.x = 0.5f;
      b.frame.view =
          glm::lookAt(Vec3(0.8f, 0.3f, 0.2f), Vec3(0, 0, -3.6f), Vec3(0, 1, 0));
      b.frame.camera_pos = Vec3(0.8f, 0.3f, 0.2f);
      b.frame.view_proj = b.frame.projection * b.frame.view;
      scene->SetRenderViews({a, b});
    }
    runtime.Update(engine);
  };
  engine.Run(callbacks);
  character.reset();
  engine.GetRenderer()->SetPostProcessing(nullptr);
  post.Cleanup();
  if (offscreen) {
    engine.GetRenderer()->WaitIdle();
    engine.GetRenderer()->DestroyTexture(offscreen_color);
    engine.GetRenderer()->DestroyTexture(offscreen_depth);
  }
  std::string error;
  if (!runtime.WritePerformanceReport(engine, &error)) {
    LOG_ERROR("{}", error);
    return 1;
  }
  return lifecycle_failed ? 1 : 0;
}
