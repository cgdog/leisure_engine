
#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/scene/node.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/scene.h>

using namespace leisure;

int main(int argc, char *argv[]) {
  SetLogLevel(LogLevel::Debug);

  auto runtime_options =
      leisure::examples::ParseExampleRuntimeOptions(argc, argv);
  if (!runtime_options.valid) {
    LOG_ERROR("{}", runtime_options.error_message);
    return -1;
  }
  leisure::examples::ExampleRuntime runtime(runtime_options);

  std::string texture_path =
      "game://compressed_textures/FlightHelmet_baseColor_basis.ktx2";
  if (!runtime_options.positional_args.empty()) {
    texture_path = runtime_options.positional_args.front();
  }

  EngineConfig config;
  config.application_name = "compressed_texture_quad";
  config.window_title = "Leisure Engine - KTX2 Texture";
  config.window_width = 960;
  config.window_height = 540;
  config.enable_performance_stats = true;

  leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config)) {
    LOG_ERROR("Failed to initialize engine");
    return -1;
  }

  auto *scene = engine.GetScene();
  auto *assets = engine.GetRenderAssets();
  auto *input = engine.GetInputSystem();
  auto *window = engine.GetWindow();

  const TextureHandle texture = assets->LoadTexture(texture_path);
  if (texture == INVALID_TEXTURE) {
    LOG_ERROR("Failed to load KTX2 texture: {}", texture_path);
    return -1;
  }

  auto pipeline =
      assets->LoadShader("game://common/shaders/textured_quad.leshader");
  if (pipeline == INVALID_SHADER) {
    LOG_ERROR("Failed to create textured quad pipeline");
    return -1;
  }

  MeshData quad;
  quad.vertices = {
      {Vec3(-0.85f, -0.85f, 0.0f), Vec3(1.0f), Vec2(0.0f, 1.0f),
       Vec3(0.0f, 0.0f, 1.0f)},
      {Vec3(0.85f, -0.85f, 0.0f), Vec3(1.0f), Vec2(1.0f, 1.0f),
       Vec3(0.0f, 0.0f, 1.0f)},
      {Vec3(0.85f, 0.85f, 0.0f), Vec3(1.0f), Vec2(1.0f, 0.0f),
       Vec3(0.0f, 0.0f, 1.0f)},
      {Vec3(-0.85f, 0.85f, 0.0f), Vec3(1.0f), Vec2(0.0f, 0.0f),
       Vec3(0.0f, 0.0f, 1.0f)},
  };
  quad.indices = {0, 1, 2, 2, 3, 0};
  const MeshHandle quad_mesh =
      assets->UploadMeshData(quad, "compressed_texture_quad:quad");
  if (quad_mesh == INVALID_MESH) {
    LOG_ERROR("Failed to upload textured quad mesh");
    return -1;
  }

  auto node = scene->CreateNodeForSetup("ktx2_quad");
  MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
  mesh_renderer->SetMesh(quad_mesh);
  Material material;
  material.SetShader(pipeline);
  material.SetTexture(leisure::ParameterId::Literal("gTexture"), texture);
  material.GetRenderState().cull_mode = CullMode::None;
  material.GetRenderState().depth_test_enable = false;
  material.GetRenderState().depth_write_enable = false;
  mesh_renderer->SetMaterialHandle(assets->CreateMaterialHandle(material));

  Camera::Config camera_config;
  camera_config.position = Vec3(0.0f, 0.0f, 2.0f);
  Camera camera(camera_config);
  scene->SetActiveCamera(&camera);

  scene->CreateUpdateScript("update_controller", [&](SceneNode &, float) {
    runtime.Update(engine);
    if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
      window->RequestClose();
    }
  });

  engine.Run();
  std::string perf_report_error;
  if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
    LOG_ERROR("{}", perf_report_error);
    return -1;
  }
  return 0;
}
