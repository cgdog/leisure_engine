#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/render/renderer.h>
#include <leisure/rhi/rhi_factory.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <filesystem>
#include <iostream>
#include <string>

using namespace leisure;

int main(int argc, char **argv) {
  if (argc != 4)
    return 1;
  const std::string backend_name(argv[1]);
  const bool initially_enabled = std::string(argv[2]) == "on";
  const std::filesystem::path output(argv[3]);
  std::filesystem::create_directories(output);

  EngineConfig config;
  if (backend_name == "d3d12")
    config.graphics_backend = RHIBackend::D3D12;
  else if (backend_name == "vulkan")
    config.graphics_backend = RHIBackend::Vulkan;
  else if (backend_name == "metal")
    config.graphics_backend = RHIBackend::Metal;
  else
    return 1;
  config.window_width = 384;
  config.window_height = 256;
  config.application_name = "leisure_shadow_receiver_test";
  config.runtime_path_overrides.runtime_root =
      std::filesystem::absolute(argv[0]).parent_path() / "shadow_fixture";
  config.graphics_adapter_preference = RHIAdapterPreference::MinimumPower;
  config.enable_cascaded_shadows = initially_enabled;
  config.cascaded_shadows.resolution = 512;
  config.cascaded_shadows.max_distance = 30.0f;
  config.enable_performance_stats = true;
  config.performance_stats.show_overlay = false;
  config.enable_graphics_debug_validation = false;

  Engine engine;
  if (!engine.Initialize(config))
    return 1;
  std::cout << "Adapter: " << engine.GetRenderer()->GetDeviceName() << '\n';
  auto *assets = engine.GetRenderAssets();
  auto *scene = engine.GetScene();
  const auto shader = assets->LoadShader("game://shaders/csm_scene.leshader");
  const auto cube = assets->CreateProceduralMesh(PrimitiveMeshType::Cube);
  const auto plane = assets->CreateProceduralMesh(PrimitiveMeshType::Quad);
  if (shader == INVALID_SHADER || cube == INVALID_MESH || plane == INVALID_MESH)
    return 1;
  const Vec3 key = Normalize(Vec3(-0.8f, 1.3f, 0.5f));
  auto object = [&](const char *name, MeshHandle mesh, Vec3 pos, Vec3 scale,
                    Vec4 color) {
    auto *node = scene->CreateNodeForSetup(name);
    auto *mesh_renderer = node->AddComponent<MeshRenderer>();
    mesh_renderer->SetMesh(mesh);
    node->GetTransform().SetPosition(pos);
    node->GetTransform().SetScale(scale);
    Material material;
    material.SetShader(shader);
    material.SetVector4(ParameterId::Literal("baseColor"), color);
    material.SetVector3(ParameterId::Literal("lightDir"), key);
    material.SetFloat(ParameterId::Literal("lightIntensity"), 1.0f);
    material.SetVector3(ParameterId::Literal("ambientColor"), Vec3(0.14f));
    mesh_renderer->SetMaterialHandle(assets->CreateMaterialHandle(material));
    return node;
  };
  object("red cube", cube, Vec3(0, 0.75f, 0), Vec3(1.5f),
         Vec4(0.9f, 0.12f, 0.04f, 1));
  auto *ground =
      object("floor", plane, Vec3(0), Vec3(10), Vec4(0.68f, 0.68f, 0.68f, 1));
  ground->GetTransform().SetRotation(Vec3(-HalfPi<float>(), 0, 0));
  auto *light =
      scene->CreateLightForSetup("key", LightComponentType::Directional);
  light->SetDirection(key);
  light->SetIntensity(1.0f);
  Camera camera;
  camera.SetAspectRatio(1.5f);
  camera.SetPosition(Vec3(4, 3.5f, 6));
  camera.LookAt(Vec3(0, 0.4f, 0));
  scene->SetActiveCamera(&camera);

  bool passed = true;
  int frame = 0;
  ApplicationCallbacks callbacks;
  callbacks.on_update = [&](float) {
    ++frame;
    if (frame == 6 || frame == 12) {
      auto settings = engine.GetCascadedShadowConfig();
      // Exercise a deferred resolution change while off, including an atlas
      // retained from an earlier enabled phase.
      if (!engine.AreCascadedShadowsEnabled()) {
        settings.resolution = frame == 6 ? 512 : 256;
        passed &= engine.SetCascadedShadowConfig(settings);
      }
      passed &=
          engine.SetCascadedShadowsEnabled(!engine.AreCascadedShadowsEnabled());
    }
    if (frame == 4 || frame == 10 || frame == 16) {
      const int phase = (frame - 4) / 6;
      const bool enabled = phase == 1 ? !initially_enabled : initially_enabled;
      uint64_t visible_triangles = 0;
      uint64_t caster_triangles = 0;
      for (const auto &pass : engine.GetPerformanceStats()
                                  ->GetSnapshot()
                                  .render_graph_pass_timings) {
        if (pass.pass_name == "Main Scene" ||
            pass.pass_name == "Forward Opaque Scene")
          visible_triangles += pass.triangles;
        if (pass.pass_name.starts_with("Directional Shadow Cascade "))
          caster_triangles += pass.triangles;
      }
      std::cout << "phase=" << phase << " enabled=" << enabled
                << " geometry=" << visible_triangles
                << " caster_triangles=" << caster_triangles << '\n';
      passed &= engine.AreCascadedShadowsEnabled() == enabled &&
                visible_triangles >= 14 && ((caster_triangles > 0) == enabled);
      const auto filename = output / ("phase" + std::to_string(phase) + ".bmp");
      engine.RequestScreenshot(filename.generic_string());
    }
    if (frame >= 18)
      engine.RequestShutdown();
  };
  Application app(std::move(callbacks));
  engine.Run(app);
  scene->SetActiveCamera(nullptr);
  engine.Shutdown();
  return passed ? 0 : 1;
}
