#include <algorithm>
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
MeshData MakePyramid() {
  MeshData mesh;
  const Vec3 white(1.0f);
  const Vec4 tangent(1.0f, 0.0f, 0.0f, 1.0f);
  auto vertex = [&](Vec3 position, Vec3 normal, Vec2 uv) {
    return Vertex{position, white, uv, normal, tangent};
  };

  // Separate side vertices preserve the four hard face normals.
  mesh.vertices = {
      vertex({-1, 0, 1}, {0, -1, 0}, {0, 0}),
      vertex({1, 0, 1}, {0, -1, 0}, {1, 0}),
      vertex({1, 0, -1}, {0, -1, 0}, {1, 1}),
      vertex({-1, 0, -1}, {0, -1, 0}, {0, 1}),
      vertex({-1, 0, 1}, {0, 0.447f, 0.894f}, {0, 0}),
      vertex({1, 0, 1}, {0, 0.447f, 0.894f}, {1, 0}),
      vertex({0, 1.5f, 0}, {0, 0.447f, 0.894f}, {0.5f, 1}),
      vertex({1, 0, 1}, {0.894f, 0.447f, 0}, {0, 0}),
      vertex({1, 0, -1}, {0.894f, 0.447f, 0}, {1, 0}),
      vertex({0, 1.5f, 0}, {0.894f, 0.447f, 0}, {0.5f, 1}),
      vertex({1, 0, -1}, {0, 0.447f, -0.894f}, {0, 0}),
      vertex({-1, 0, -1}, {0, 0.447f, -0.894f}, {1, 0}),
      vertex({0, 1.5f, 0}, {0, 0.447f, -0.894f}, {0.5f, 1}),
      vertex({-1, 0, -1}, {-0.894f, 0.447f, 0}, {0, 0}),
      vertex({-1, 0, 1}, {-0.894f, 0.447f, 0}, {1, 0}),
      vertex({0, 1.5f, 0}, {-0.894f, 0.447f, 0}, {0.5f, 1}),
  };
  mesh.indices = {0, 2, 1, 0, 3, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  return mesh;
}
} // namespace

int main() {
  EngineConfig config;
  config.application_name = "custom_mesh";
  config.window_title = "Leisure Engine - Custom Triangle Mesh";
  config.window_width = 1280;
  config.window_height = 720;

  Engine engine;
  if (!engine.Initialize(config))
    return 1;
  auto *assets = engine.GetRenderAssets();
  auto result =
      assets->CreateCustomMesh(MakePyramid(), "example:custom_pyramid");
  if (!result) {
    LOG_ERROR("Custom mesh creation failed: {}", result.error);
    return 1;
  }
  const ShaderHandle shader =
      assets->LoadShader("engine://shaders/simple_color.leshader");
  if (shader == INVALID_SHADER)
    return 1;

  auto *node = engine.GetScene()->CreateNodeForSetup("CustomPyramid");
  MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
  mesh_renderer->SetMesh(result.handle);
  Material material;
  material.SetShader(shader);
  material.SetVector4(ParameterId::Literal("baseColor"),
                      Vec4(0.15f, 0.65f, 0.95f, 1.0f));
  mesh_renderer->SetMaterialHandle(assets->CreateMaterialHandle(material));

  Camera::Config camera_config;
  camera_config.position = Vec3(0.0f, 1.4f, 4.0f);
  Camera camera(camera_config);
  camera.LookAt(Vec3(0.0f, 0.65f, 0.0f));
  engine.GetScene()->SetActiveCamera(&camera);

  float angle = 0.0f;
  engine.GetScene()->CreateUpdateScript(
      "custom_mesh_controller", [&](SceneNode &, float delta_time) {
    if (engine.GetInputSystem()->GetKeyboard()->IsKeyDown(KeyCode::Escape))
      engine.RequestShutdown();
    angle += delta_time * 0.6f;
    node->GetTransform().SetRotation({0.0f, angle, 0.0f});
  });
  engine.Run();
  return 0;
}
