#include "gaussian_viewer.h"

#include "../common/example_runtime_options.h"
#include <cmath>
#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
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

namespace leisure::examples {

int RunGaussianViewer(int argc, char **argv, std::string title,
                      GaussianSource source) {
  SetLogLevel(LogLevel::Info);
  bool no_ui = false, sh0 = false, linear = false, post_enabled = false,
       split = false, orbit = false, walk = false, proxy = false,
       offscreen = false, validate_lifecycle = false, instances = false;
  int camera_index = 0;
  bool fullscreen = false, uncapped = false;
  uint32_t width = 1200, height = 800;
  std::string asset;
  for (int i = 1; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (arg == "--fullscreen")
      fullscreen = true;
    if (arg == "--uncapped")
      uncapped = true;
    if (arg.starts_with("--width=") || arg.starts_with("--height=")) {
      const bool is_width = arg.starts_with("--width=");
      uint64_t size = 0;
      if (!detail::ParseUnsigned(
              std::string(arg.substr(is_width ? 8 : 9)), &size) ||
          size == 0 || size > 16384) {
        LOG_ERROR("Window dimensions must be between 1 and 16384: {}", arg);
        return 1;
      }
      (is_width ? width : height) = uint32_t(size);
    }
    if (arg == "--synthetic") {
      LOG_ERROR("Launch gaussian_splatting_synthetic directly.");
      return 1;
    }
    if (arg == "--validate-lifecycle")
      validate_lifecycle = true;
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
  const auto *default_ply = std::get_if<GaussianPly>(&source);
  if (!asset.empty() && (!default_ply || asset != default_ply->path)) {
    source = GaussianPly{asset, {}};
    title = "Custom PLY";
  }
  const auto *generated = std::get_if<GaussianAssetData>(&source);
  if (validate_lifecycle && !generated) {
    LOG_ERROR("--validate-lifecycle requires gaussian_splatting_synthetic "
              "without an asset override.");
    return 1;
  }
  auto options = ParseExampleRuntimeOptions(argc, argv);
  if (!options.valid) {
    LOG_ERROR("{}", options.error_message);
    return 1;
  }
  ExampleRuntime runtime(std::move(options));
  EngineConfig config;
  config.application_name = "Gaussian Splatting";
  config.window_title = "Leisure Engine | 3DGS " + title;
  config.window_width = width;
  config.window_height = height;
  config.window_mode = fullscreen ? WindowMode::BorderlessFullscreen
                                  : WindowMode::Windowed;
  if (uncapped)
    config.presentation_policy = PresentationPolicy::UncappedAllowTearing;
  config.enable_performance_stats = true;
  config.enable_tool_ui = true;
  config.performance_stats.enable_gpu_timestamps = true;
  config.performance_stats.enable_memory_snapshots = true;
  config.enable_physics = walk;
  if (no_ui) {
    config.performance_stats.show_overlay = false;
    config.enable_tool_ui = false;
  }
  ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config))
    return 1;
  const std::string device_name = engine.GetRenderer()->GetDeviceName();
  LOG_INFO("3DGS GPU: {} ({}x{})", device_name,
           engine.GetRenderer()->GetRenderWidth(),
           engine.GetRenderer()->GetRenderHeight());
  GaussianHandle handle;
  if (generated) {
    handle = engine.GetRenderer()->CreateGaussianAsset(*generated);
  } else {
    const auto &ply = std::get<GaussianPly>(source);
    std::string error;
    handle = engine.GetRenderAssets()->LoadGaussianAsset(ply.path, ply.settings,
                                                         &error);
    if (!handle.IsValid()) {
      LOG_ERROR("{}", error);
      if (ply.path == "game://gaussian_splatting/bonsai.ply") {
#ifdef __EMSCRIPTEN__
        LOG_ERROR("Rebuild gaussian_splatting_bonsai with a valid "
                  "LEISURE_WEB_BONSAI_FILE.");
#else
        const auto destination = engine.GetResourceManager()
                                     ->Locate(ply.path).physical_path.generic_u8string();
        LOG_ERROR("Run python tools/fetch_gaussian_bonsai.py --output \"{}\" "
                  "or launch gaussian_splatting_synthetic for the offline scene.",
                  std::string(destination.begin(), destination.end()));
#endif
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
  auto *node = scene->CreateNodeForSetup(title);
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
  offscreen_depth_desc.filter = RHISamplerFilter::Nearest;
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
      ui.Text(title);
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
        handle = engine.GetRenderer()->CreateGaussianAsset(*generated);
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

} // namespace leisure::examples
