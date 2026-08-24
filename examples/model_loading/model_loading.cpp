#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/scene/light_component.h>

using namespace leisure;

int main(int argc, char **argv) {
  auto runtime_options =
      leisure::examples::ParseExampleRuntimeOptions(argc, argv);
  if (!runtime_options.valid) {
    LOG_ERROR("{}", runtime_options.error_message);
    return 1;
  }
  leisure::examples::ExampleRuntime runtime(std::move(runtime_options));

  EngineConfig config;
  config.application_name = "Leisure Model Loading";
  config.window_title = "Leisure Engine - Unified Model Loading";
  config.window_width = 1280;
  config.window_height = 720;
  config.enable_performance_stats = true;

  leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
  Engine engine;
  if (!engine.Initialize(config)) {
    return 1;
  }

  Scene *scene = engine.GetScene();
  const SceneNodeHandle imported_models =
      scene->CreateNode("Imported Models");
  ModelLoadOptions gltf_options;
  gltf_options.parent = imported_models;
  gltf_options.name = "glTF model";
  gltf_options.local_transform =
      Translate(Mat4(1.0f), Vec3(-1.25f, 0.0f, 0.0f));
  const ModelLoadResult gltf = engine.LoadModel(
      "game://DamagedHelmet.glb", gltf_options);
  if (!gltf) {
    LOG_ERROR("glTF LoadModel failed: {}", gltf.error);
    return 1;
  }

  ModelLoadOptions fbx_options;
  fbx_options.parent = imported_models;
  fbx_options.name = "FBX model";
  fbx_options.local_transform = Scale(
      Translate(Mat4(1.0f), Vec3(1.25f, 0.5f, 0.0f)), Vec3(100.0f));
  const ModelLoadResult fbx =
      engine.LoadModel("game://cube.fbx", fbx_options);
  if (!fbx) {
    LOG_ERROR("FBX LoadModel failed: {}", fbx.error);
    return 1;
  }
  ModelLoadOptions embedded_fbx_options;
  embedded_fbx_options.parent = imported_models;
  embedded_fbx_options.name = "Embedded-texture FBX model";
  embedded_fbx_options.local_transform = Scale(
      Translate(Mat4(1.0f), Vec3(0.0f, -0.8f, -1.5f)), Vec3(60.0f));
  const ModelLoadResult embedded_fbx = engine.LoadModel(
      "game://embedded/cube.fbx", embedded_fbx_options);
  if (!embedded_fbx) {
    LOG_ERROR("Embedded-texture FBX LoadModel failed: {}",
              embedded_fbx.error);
    return 1;
  }
  SceneNode *gltf_root = scene->GetNode(gltf.root);
  SceneNode *fbx_root = scene->GetNode(fbx.root);
  SceneNode *embedded_fbx_root = scene->GetNode(embedded_fbx.root);
  SceneNode *models_root = scene->GetNode(imported_models);
  if (!gltf_root || !fbx_root || !embedded_fbx_root || !models_root ||
      gltf_root->GetParent() != models_root ||
      fbx_root->GetParent() != models_root ||
      embedded_fbx_root->GetParent() != models_root) {
    LOG_ERROR("LoadModel did not preserve the requested model root parent");
    return 1;
  }

  auto *ambient =
      scene->CreateLightForSetup("ambient", LightComponentType::Ambient);
  ambient->SetColor(Vec3(0.25f));
  ambient->SetIntensity(1.0f);
  auto *sun = scene->CreateLightForSetup(
      "sun", LightComponentType::Directional);
  sun->SetDirection(Vec3(1.0f, 2.0f, 1.0f));
  sun->SetIntensity(3.0f);

  Camera::Config camera_config;
  camera_config.position = Vec3(0.0f, 1.5f, 5.0f);
  camera_config.rotation = Vec3(Radians(-11.0f), 0.0f, 0.0f);
  camera_config.near_plane = 0.05f;
  camera_config.far_plane = 100.0f;
  Camera camera(camera_config);
  scene->SetActiveCamera(&camera);

  ApplicationCallbacks application;
  application.on_update = ([&](float) { runtime.Update(engine); });
  engine.Run(application);
  return 0;
}
