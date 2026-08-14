
#include <algorithm>
#include <cmath>
#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

using namespace leisure;

namespace {
constexpr ParameterId kTint = ParameterId::FromName("tint");
constexpr ParameterId kTime = ParameterId::FromName("time");
constexpr ParameterId kWaveStrength = ParameterId::FromName("waveStrength");
} // namespace

int main(int argc, char *argv[]) {
  SetLogLevel(LogLevel::Debug);
  LOG_INFO("=== Custom Shader Example ===");

  EngineConfig config;
  config.window_title = "Leisure Engine - Custom Shader Material";
  config.window_width = 1280;
  config.window_height = 720;
  config.enable_performance_stats = true;

  Engine engine;
  if (!engine.Initialize(config)) {
    LOG_ERROR("Failed to initialize engine");
    return -1;
  }

  auto *scene = engine.GetScene();
  auto *assets = engine.GetRenderAssets();
  auto *window = engine.GetWindow();
  auto *input = engine.GetInputSystem();

  MeshHandle mesh_handle =
      assets->CreateProceduralMesh(PrimitiveMeshType::Sphere);
  if (mesh_handle == INVALID_MESH) {
    LOG_ERROR("Failed to create renderer mesh");
    return -1;
  }

  const ShaderHandle shader =
      assets->LoadShader("game://custom_shader/shaders/custom_wave.leshader");
  if (shader == INVALID_SHADER) {
    LOG_ERROR("Failed to create custom Shader");
    return -1;
  }

  auto node = scene->CreateNodeForSetup("custom_wave_sphere");
  MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
  mesh_renderer->SetMesh(mesh_handle);
  node->GetTransform().SetScale(Vec3(1.1f));

  Material material;
  material.SetShader(shader);
  const MaterialHandle base_material = assets->CreateMaterialHandle(material);
  MaterialInstance material_instance(base_material);
  material_instance.SetVector4(kTint, Vec4(0.15f, 0.85f, 1.0f, 1.0f));
  material_instance.SetFloat(kTime, 0.0f);
  material_instance.SetFloat(kWaveStrength, 0.05f);
  const MaterialHandle material_handle =
      assets->CreateMaterialInstanceHandle(material_instance);
  if (base_material == INVALID_MATERIAL ||
      material_handle == INVALID_MATERIAL) {
    LOG_ERROR("Failed to create Material/MaterialInstance resources");
    return -1;
  }
  mesh_renderer->SetMaterialHandle(material_handle);

  Camera::Config camera_config;
  camera_config.position = Vec3(0.0f, 0.25f, 3.0f);
  camera_config.near_plane = 0.05f;
  camera_config.far_plane = 100.0f;
  Camera camera(camera_config);
  camera.LookAt(Vec3(0.0f));
  scene->SetActiveCamera(&camera);

  float elapsed = 0.0f;

  scene->CreateUpdateScript("update_controller", [&](SceneNode &,
                                                     float delta_time) {
    elapsed += delta_time;
    if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
      window->RequestClose();
      return;
    }

    node->GetTransform().SetRotation(Vec3(0.0f, elapsed * 0.7f, 0.0f));

    const MaterialInstance *stored_instance =
        engine.GetRenderer()->GetMaterialInstanceResource(material_handle);
    if (stored_instance) {
      MaterialInstance current = *stored_instance;
      current.SetFloat(kTime, elapsed);
      current.SetFloat(kWaveStrength,
                       0.04f +
                           0.02f * (0.5f + 0.5f * std::sin(elapsed * 1.7f)));
      current.SetVector4(kTint, Vec4(0.2f + 0.2f * std::sin(elapsed * 0.8f),
                                     0.75f, 1.0f, 1.0f));
      engine.GetRenderer()->UpdateMaterialInstanceResource(material_handle,
                                                           current);
    }
  });

  engine.Run();

  LOG_INFO("Application exited successfully");
  return 0;
}
