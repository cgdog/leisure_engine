
#include "../common/example_runtime_options.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/terrain/terrain.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <leisure/core/logger.h>
#include <leisure/math/math.h>

using namespace leisure;

namespace {

constexpr float kMinCameraDistance = 5.0f;
constexpr float kMaxCameraDistance = 24.0f;

// Shorten the orbit at the first ridge along the sight line. Keep the user's
// requested distance so the camera pulls back again once the view is clear.
float TerrainCameraDistance(const Terrain &terrain, const Vec3 &target,
                            const Vec3 &forward, float distance) {
  constexpr float kClearance = 0.35f;
  constexpr float kStep = 0.5f; // Half a grid cell on this terrain.
  const Vec2 half_size = terrain.GetDesc().size * 0.5f;
  float previous_distance = 0.0f;
  float previous_gap =
      target.y - terrain.GetHeight(target.x, target.z) - kClearance;
  while (previous_distance < distance) {
    const float d = std::min(previous_distance + kStep, distance);
    const Vec3 point = target - forward * d;
    if (std::abs(point.x) > half_size.x || std::abs(point.z) > half_size.y) {
      break;
    }
    const float gap =
        point.y - terrain.GetHeight(point.x, point.z) - kClearance;
    if (gap <= 0.0f) {
      return Mix(previous_distance, d, previous_gap / (previous_gap - gap));
    }
    previous_distance = d;
    previous_gap = gap;
  }
  return distance;
}

Material MakeTerrainMaterial() {
  Material material;
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                      Vec4(0.72f, 0.78f, 0.58f, 1.0f));
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"), 0.0f);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"), 0.82f);
  material.SetFloat(leisure::ParameterId::Literal("occlusionStrength"), 1.0f);
  material.SetFloat(leisure::ParameterId::Literal("emissiveStrength"), 0.0f);
  return material;
}

Material MakeObjectMaterial(const Vec4 &color) {
  Material material;
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"), color);
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"), 0.0f);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"), 0.55f);
  material.SetFloat(leisure::ParameterId::Literal("occlusionStrength"), 1.0f);
  material.SetFloat(leisure::ParameterId::Literal("emissiveStrength"), 0.0f);
  return material;
}

} // namespace

int main(int argc, char *argv[]) {
  SetLogLevel(LogLevel::Debug);
  auto runtime_options =
      leisure::examples::ParseExampleRuntimeOptions(argc, argv);
  if (!runtime_options.valid) {
    LOG_ERROR("{}", runtime_options.error_message);
    return -1;
  }
  leisure::examples::ExampleRuntime runtime(runtime_options);

  EngineConfig config;
  config.window_title = "Leisure Engine - Terrain";
  config.window_width = 1440;
  config.window_height = 900;
  config.enable_tool_ui = true;
  config.enable_performance_stats = true;
  config.enable_cascaded_shadows = true;
  config.cascaded_shadows.resolution = 2048;
  config.cascaded_shadows.cascade_count = 4;
  config.cascaded_shadows.max_distance = 120.0f;
  config.cascaded_shadows.depth_padding = 35.0f;
  config.cascaded_shadows.bias = 0.00045f;
  config.cascaded_shadows.normal_bias = 0.0010f;

  leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config))
    return -1;

  IRenderer *renderer = engine.GetRenderer();
  RenderAssetManager *assets = engine.GetRenderAssets();
  Scene *scene = engine.GetScene();
  auto *window = engine.GetWindow();
  auto *input = engine.GetInputSystem();

  auto pipeline =
      assets->LoadShader("game://common/shaders/physics_pbr.leshader");
  if (pipeline == INVALID_SHADER)
    return -1;

  if (!engine.LoadEnvironmentMap("game://physics/environment.hdr", 256, 0.65f,
                                 false)) {
    LOG_WARN("Terrain example could not load environment.hdr");
  }

  TerrainDesc terrain_desc;
  terrain_desc.size = Vec2(96.0f, 96.0f);
  terrain_desc.component_count_x = 4;
  terrain_desc.component_count_z = 4;
  terrain_desc.quads_per_component = 24;
  terrain_desc.height_scale = 1.0f;
  terrain_desc.uv_scale = Vec2(12.0f);
  terrain_desc.height_function = [](float x, float z) {
    const float rolling =
        std::sin(x * 0.12f) * 1.4f + std::cos(z * 0.16f) * 1.0f;
    const float ridge = std::sin((x + z) * 0.055f) * 1.8f;
    const float basin =
        -std::exp(-(x * x + (z + 10.0f) * (z + 10.0f)) / 420.0f) * 2.0f;
    return rolling + ridge + basin;
  };

  Terrain terrain;
  if (!terrain.Initialize(renderer, terrain_desc))
    return -1;

  std::vector<SceneNodeHandle> nodes;
  Material terrain_material = MakeTerrainMaterial();
  terrain_material.SetShader(pipeline);
  const MaterialHandle terrain_material_handle =
      assets->CreateMaterialHandle(terrain_material);
  const SceneNodeHandle terrain_node =
      terrain.CreateNode(scene, terrain_material_handle);
  if (!terrain_node)
    return -1;
  nodes.push_back(terrain_node);

  const MeshHandle sphere =
      assets->CreateProceduralMesh(PrimitiveMeshType::Sphere);
  const MeshHandle cube = assets->CreateProceduralMesh(PrimitiveMeshType::Cube);
  const MeshHandle capsule =
      assets->CreateProceduralMesh(PrimitiveMeshType::Capsule);
  if (sphere == INVALID_MESH || cube == INVALID_MESH ||
      capsule == INVALID_MESH) {
    return -1;
  }

  auto add_marker = [&](const std::string &name, MeshHandle mesh,
                        const Vec3 &position, const Vec3 &scale,
                        const Vec4 &color) {
    auto node = scene->CreateNodeForSetup(name);
    MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
    mesh_renderer->SetMesh(mesh);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    Material material = MakeObjectMaterial(color);
    material.SetShader(pipeline);
    mesh_renderer->SetMaterialHandle(assets->CreateMaterialHandle(material));
    nodes.push_back(node->GetHandle());
    return node;
  };
  add_marker("terrain_marker_a", sphere,
             {-14.0f, terrain.GetHeight(-14.0f, -12.0f) + 1.1f, -12.0f},
             {1.5f, 1.5f, 1.5f}, {0.78f, 0.24f, 0.20f, 1.0f});
  add_marker("terrain_marker_b", cube,
             {8.0f, terrain.GetHeight(8.0f, -20.0f) + 1.1f, -20.0f},
             {2.2f, 2.2f, 2.2f}, {0.20f, 0.42f, 0.82f, 1.0f});
  add_marker("terrain_marker_c", sphere,
             {18.0f, terrain.GetHeight(18.0f, 6.0f) + 1.2f, 6.0f},
             {1.8f, 1.8f, 1.8f}, {0.30f, 0.72f, 0.38f, 1.0f});

  constexpr float kCharacterRadius = 0.48f;
  constexpr float kCharacterHalfHeight = kCharacterRadius * 2.0f;
  Vec3 character_position(
      0.0f, terrain.GetHeight(0.0f, -2.0f) + kCharacterHalfHeight, -2.0f);
  Vec3 character_velocity(0.0f);
  bool character_grounded = true;
  auto character =
      add_marker("terrain_character", capsule, character_position,
                 Vec3(kCharacterRadius * 2.0f), {0.95f, 0.72f, 0.18f, 1.0f});

  auto *ambient_light =
      scene->CreateLightForSetup("ambient_light", LightComponentType::Ambient);
  ambient_light->SetColor(Vec3(0.10f, 0.12f, 0.13f));
  ambient_light->SetIntensity(1.0f);

  bool shadows_enabled = true;
  float camera_distance = 11.5f;
  float character_speed = 8.0f;
  Vec3 light_direction = Normalize(Vec3(0.75f, 0.48f, 0.35f));
  Vec3 light_color = Vec3(1.0f, 0.92f, 0.78f);
  float light_intensity = 4.2f;
  const SceneNodeHandle sun_light_handle =
      scene->CreateLight("sun_light", LightComponentType::Directional);
  if (!sun_light_handle)
    return -1;
  Camera::Config camera_config;
  camera_config.rotation.x = Radians(-28.0f);
  camera_config.fov = Radians(58.0f);
  camera_config.near_plane = 0.1f;
  camera_config.far_plane = 180.0f;
  Camera camera(camera_config);
  scene->SetActiveCamera(&camera);
  ApplicationCallbacks application;
  application.on_tool_ui = ([&](ToolUI &ui) {
    ui.SetNextWindowSize(360.0f, 0.0f);
    if (ui.BeginWindow("Terrain")) {
      ui.Text("WASD: move   Space: jump");
      ui.Text("RMB drag / arrows: look   Wheel: zoom");
      if (ui.Checkbox("Directional shadows", &shadows_enabled)) {
        engine.SetCascadedShadowsEnabled(shadows_enabled);
      }
      ui.ColorEdit3("Light color", &light_color);
      ui.SliderFloat("Light intensity", &light_intensity, 0.0f, 8.0f);
      ui.SliderFloat("Camera distance", &camera_distance, kMinCameraDistance,
                     kMaxCameraDistance);
      ui.SliderFloat("Character speed", &character_speed, 2.0f, 14.0f);
      CascadedShadowConfig shadow_settings = engine.GetCascadedShadowConfig();
      bool shadow_settings_changed = ui.SliderFloat(
          "Shadow bias", &shadow_settings.bias, 0.0f, 0.003f, "%.5f");
      shadow_settings_changed =
          ui.SliderFloat("Normal bias", &shadow_settings.normal_bias, 0.0f,
                         0.006f, "%.5f") ||
          shadow_settings_changed;
      if (shadow_settings_changed) {
        engine.SetCascadedShadowConfig(shadow_settings);
      }
      ui.TextFormat("Components: %u x %u", terrain_desc.component_count_x,
                    terrain_desc.component_count_z);
      ui.TextFormat("Quads/component: %u", terrain_desc.quads_per_component);
    }
    ui.EndWindow();
    // Newly opened tool windows take keyboard focus, even before interaction.
    if (runtime.FrameCount() == 0 ||
        (!ui.WantsMouseCapture() &&
         input->GetMouse()->WasButtonPressedThisFrame(MouseButton::Right))) {
      ui.ClearWindowFocus();
    }
  });

  InputActionMap *gameplay = input->FindActionMap(DefaultInputActions::kMap);
  if (!gameplay)
    return -1;
  const auto *move_action = gameplay->FindAction(DefaultInputActions::kMove);
  const auto *jump = gameplay->FindAction(DefaultInputActions::kJump);
  const auto *look = gameplay->FindAction(DefaultInputActions::kLook);
  const auto *drag = gameplay->FindAction(DefaultInputActions::kSecondary);
  const auto *zoom = gameplay->FindAction(DefaultInputActions::kZoom);
  const auto *pause = gameplay->FindAction(DefaultInputActions::kPause);
  if (!move_action || !jump || !look || !drag || !zoom || !pause)
    return -1;
  auto &arrows =
      gameplay->AddAction("TerrainOrbit", InputActionValueType::Axis2D);
  arrows.AddBinding(InputBinding::CreateKeyboardVector2(
      KeyCode::Up, KeyCode::Down, KeyCode::Left, KeyCode::Right));

  scene->CreateUpdateScript("update_controller", [&](SceneNode &,
                                                     float delta_time) {
    runtime.Update(engine);
    delta_time = runtime.DeltaTime(delta_time);
    if (pause->WasPressedThisFrame()) {
      window->RequestClose();
    }

    constexpr float kMouseSensitivity = 0.0035f;
    constexpr float kTurnSpeed = 1.6f;
    Vec3 rotation = camera.GetRotation();
    const Vec2 turn = arrows.ReadValue().AsVector2() * kTurnSpeed * delta_time;
    rotation.y -= turn.x;
    rotation.x += turn.y * 0.6f;
    // The press frame can include pointer motion from before the drag.
    if (drag->IsPressed() && !drag->WasPressedThisFrame()) {
      const Vec2 delta = look->ReadValue().AsVector2();
      rotation.y -= delta.x * kMouseSensitivity;
      rotation.x -= delta.y * kMouseSensitivity;
    }
    rotation.y = std::remainder(rotation.y, 2.0f * Pi<float>());
    rotation.x = Clamp(rotation.x, Radians(-72.0f), Radians(-12.0f));
    camera.SetRotation(rotation);
    camera_distance = Clamp(camera_distance - zoom->ReadValue().AsVector2().y,
                            kMinCameraDistance, kMaxCameraDistance);

    // Project this frame's view onto the ground so turning and moving together
    // use the same heading, and looking down never slows the character.
    Vec3 forward = camera.GetForward();
    forward.y = 0.0f;
    const Vec2 axes = move_action->ReadValue().AsVector2();
    const Vec3 move = Normalize(forward) * axes.y + camera.GetRight() * axes.x;
    if (jump->WasPressedThisFrame() && character_grounded) {
      character_velocity.y = 7.0f;
      character_grounded = false;
    }

    character_position.x += move.x * character_speed * delta_time;
    character_position.z += move.z * character_speed * delta_time;
    const float half_size_x = terrain_desc.size.x * 0.5f - 1.0f;
    const float half_size_z = terrain_desc.size.y * 0.5f - 1.0f;
    character_position.x =
        Clamp(character_position.x, -half_size_x, half_size_x);
    character_position.z =
        Clamp(character_position.z, -half_size_z, half_size_z);

    character_velocity.y -= 18.0f * delta_time;
    character_position.y += character_velocity.y * delta_time;
    const float ground_height =
        terrain.GetHeight(character_position.x, character_position.z) +
        kCharacterHalfHeight;
    if (character_position.y <= ground_height) {
      character_position.y = ground_height;
      character_velocity.y = 0.0f;
      character_grounded = true;
    }
    character->GetTransform().SetPosition(character_position);
    if (Dot(move, move) > 0.0001f) {
      const float yaw = std::atan2(-move.x, -move.z);
      character->GetTransform().SetRotation(Vec3(0.0f, yaw, 0.0f));
    }

    const float aspect =
        static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
        static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
    const Vec3 target = character_position + Vec3(0.0f, 0.75f, 0.0f);
    const float distance = TerrainCameraDistance(
        terrain, target, camera.GetForward(), camera_distance);
    camera.SetAspectRatio(aspect);
    camera.SetPosition(target - camera.GetForward() * distance);

    if (LightComponent *sun_light = scene->GetLight(sun_light_handle)) {
      sun_light->SetDirection(light_direction);
      sun_light->SetColor(light_color);
      sun_light->SetIntensity(light_intensity);
    }
  });

  engine.Run(application);
  std::string perf_report_error;
  const bool wrote_perf_report =
      runtime.WritePerformanceReport(engine, &perf_report_error);
  terrain.Cleanup();
  if (!wrote_perf_report) {
    LOG_ERROR("{}", perf_report_error);
    return -1;
  }
  return 0;
}
