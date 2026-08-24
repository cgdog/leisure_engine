#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_device.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <algorithm>
#include <array>
#include <utility>

using namespace leisure;

int main(int argc, char** argv) {
  auto options = leisure::examples::ParseExampleRuntimeOptions(argc, argv);
  if (!options.valid) return 1;
  leisure::examples::ExampleRuntime runtime(std::move(options));

  EngineConfig config;
  config.application_name = "scene_picking";
  config.window_title = "Leisure Engine - Scene Picking";
  config.window_width = 1280;
  config.window_height = 720;
  leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config)) return 1;

  Scene* scene = engine.GetScene();
  RenderAssetManager* assets = engine.GetRenderAssets();
  ResourceManager* resources = engine.GetResourceManager();
  const MeshResourceHandle cube_resource = resources->CreateProceduralMesh("cube");
  const MeshHandle cube = assets->UploadMesh(cube_resource, 0, "picking:cube");
  const ShaderHandle shader =
      assets->LoadShader("engine://shaders/simple_color.leshader");
  if (cube == INVALID_MESH || shader == INVALID_SHADER) return 1;

  auto make_material = [&](const Vec4& color) {
    Material material;
    material.SetShader(shader);
    material.SetVector4(ParameterId::FromName("baseColor"), color);
    return assets->CreateMaterialHandle(material);
  };
  const MaterialHandle normal_material = make_material({0.15f, 0.55f, 0.95f, 1.0f});
  const MaterialHandle selected_material = make_material({1.0f, 0.45f, 0.08f, 1.0f});

  std::array<SceneNodeHandle, 3> nodes{};
  for (size_t i = 0; i < nodes.size(); ++i) {
    SceneNode* node = scene->CreateNodeForSetup("PickableCube");
    MeshRenderer *mesh_renderer = node->AddComponent<MeshRenderer>();
    mesh_renderer->SetMesh(cube);
    mesh_renderer->SetMaterialHandle(normal_material);
    node->SetPickingBounds({.center = Vec3(0.0f), .radius = 0.87f});
    node->GetTransform().SetPosition({static_cast<float>(i) * 2.2f - 2.2f,
                                      0.0f, 0.0f});
    nodes[i] = node->GetHandle();
  }

  Camera::Config camera_config;
  camera_config.position = {0.0f, 1.2f, 7.0f};
  Camera camera(camera_config);
  camera.LookAt({0.0f, 0.0f, 0.0f});
  scene->SetActiveCamera(&camera);
  SceneNodeHandle selected;
  bool select_center = std::find(runtime.Options().positional_args.begin(),
                                 runtime.Options().positional_args.end(),
                                 "select-center") !=
                       runtime.Options().positional_args.end();

  auto select_at = [&](const Vec2& screen_position) {
    if (SceneNode* previous = scene->GetNode(selected)) {
      if (MeshRenderer *mesh_renderer =
              previous->GetComponent<MeshRenderer>()) {
        mesh_renderer->SetMaterialHandle(normal_material);
      }
    }
    IWindow* window = engine.GetWindow();
    const ScenePickResult hit = scene->PickScreenPoint(
        camera, screen_position,
        Vec2(std::max(window->GetContentWidth(), 1),
             std::max(window->GetContentHeight(), 1)));
    selected = hit.node;
    if (SceneNode* picked = scene->GetNode(selected)) {
      if (MeshRenderer *mesh_renderer = picked->GetComponent<MeshRenderer>()) {
        mesh_renderer->SetMaterialHandle(selected_material);
      }
    }
  };

  ApplicationCallbacks application;
  application.on_update = ([&](float) {
    runtime.Update(engine);
    const IKeyboardDevice* keyboard = engine.GetInputSystem()->GetKeyboard();
    const IMouseDevice* mouse = engine.GetInputSystem()->GetMouse();
    if (keyboard->WasKeyPressedThisFrame(KeyCode::Escape)) engine.RequestShutdown();
    if (select_center) {
      IWindow* window = engine.GetWindow();
      select_at(Vec2(window->GetContentWidth() * 0.5f,
                     window->GetContentHeight() * 0.5f));
      select_center = false;
    } else if (mouse->WasButtonPressedThisFrame(MouseButton::Left)) {
      select_at(mouse->GetPosition());
    }
  });

  engine.Run(application);
  return 0;
}
