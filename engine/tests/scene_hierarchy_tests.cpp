#include <leisure/scene/camera_component.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <cstring>
#include <gtest/gtest.h>

namespace leisure {
namespace {

size_t RootNodeCount(const Scene &scene) {
  size_t count = 0;
  scene.ForEachRootNode([&count](const SceneNode &) { ++count; });
  return count;
}

size_t ChildCount(const SceneNode &node) {
  size_t count = 0;
  node.ForEachChild([&count](const SceneNode &) { ++count; });
  return count;
}

bool HasRootNode(const Scene &scene, const SceneNode *expected) {
  bool found = false;
  scene.ForEachRootNode(
      [&](const SceneNode &node) { found = found || &node == expected; });
  return found;
}

bool HasChild(const SceneNode &parent, const SceneNode *expected) {
  bool found = false;
  parent.ForEachChild(
      [&](const SceneNode &child) { found = found || &child == expected; });
  return found;
}

} // namespace

TEST(MeshRendererMaterialTest, SlotRequiresMaterialResource) {
  MeshRenderer renderer;
  renderer.SetMesh(MeshHandle::FromParts(11, 1));
  EXPECT_FALSE(renderer.HasRenderableSubmesh());
  renderer.SetMaterialHandle(MaterialHandle::FromParts(21, 1));

  ASSERT_NE(renderer.GetSubmeshSlot(0), nullptr);
  EXPECT_EQ(renderer.GetSubmeshSlot(0)->material_handle,
            MaterialHandle::FromParts(21, 1));
  EXPECT_TRUE(renderer.HasRenderableSubmesh());
}

TEST(ScenePickingTest, RayReturnsClosestVisibleLayerMatchedNode) {
  Scene scene;
  SceneNode* near_node = scene.CreateNodeForSetup("Near");
  near_node->SetPickingBounds({.center = Vec3(0.0f), .radius = 1.0f});
  near_node->GetTransform().SetPosition(Vec3(0.0f, 0.0f, -3.0f));
  SceneNode* far_node = scene.CreateNodeForSetup("Far");
  far_node->SetPickingBounds({.center = Vec3(0.0f), .radius = 1.0f});
  far_node->GetTransform().SetPosition(Vec3(0.0f, 0.0f, -7.0f));

  const ScenePickResult hit = scene.PickRay(
      {.origin = Vec3(0.0f), .direction = Vec3(0.0f, 0.0f, -1.0f)});

  ASSERT_TRUE(hit);
  EXPECT_EQ(hit.node, near_node->GetHandle());
  EXPECT_NEAR(hit.distance, 2.0f, 0.0001f);
  near_node->SetVisible(false);
  EXPECT_EQ(scene.PickRay({.origin = Vec3(0.0f),
                          .direction = Vec3(0.0f, 0.0f, -1.0f)}).node,
            far_node->GetHandle());
}

TEST(ScenePickingTest, ScreenCenterRayHitsCameraForwardNode) {
  Scene scene;
  SceneNode* node = scene.CreateNodeForSetup("Center");
  node->SetPickingBounds({.center = Vec3(0.0f), .radius = 0.5f});
  node->GetTransform().SetPosition(Vec3(0.0f, 0.0f, -3.0f));
  Camera::Config config;
  config.position = Vec3(0.0f);
  config.aspect_ratio = 16.0f / 9.0f;
  Camera camera(config);
  camera.LookAt(Vec3(0.0f, 0.0f, -1.0f));

  const ScenePickResult hit = scene.PickScreenPoint(
      camera, Vec2(640.0f, 360.0f), Vec2(1280.0f, 720.0f));
  ASSERT_TRUE(hit);
  EXPECT_EQ(hit.node, node->GetHandle());
}

TEST(MeshRendererShaderTest, SparseOverridesReachDrawCall) {
  Scene scene;
  SceneNode *node = scene.CreateNodeForSetup("Mesh");
  MeshRenderer *renderer = node->AddComponent<MeshRenderer>();
  renderer->SetMesh(MeshHandle::FromParts(11, 1));
  renderer->SetMaterialHandle(MaterialHandle::FromParts(42, 1));
  renderer->GetSubmeshMaterialOverrides(0)->SetFloat(
      leisure::ParameterId::Literal("roughness"), 0.25f);
  scene.Update(0.0f);
  RenderFrameData frame_data;
  scene.BuildRenderFrameData(&frame_data);
  ASSERT_EQ(frame_data.draws.size(), 1u);
  const DrawCall &draw = frame_data.draws.front();
  const MaterialValue *value = draw.material.GetValue("roughness");
  ASSERT_NE(value, nullptr);
  ASSERT_EQ(value->data.size(), sizeof(float));
  float roughness = 0.0f;
  std::memcpy(&roughness, value->data.data(), sizeof(roughness));
  EXPECT_FLOAT_EQ(roughness, 0.25f);
}

TEST(MeshRendererShaderTest, StableMaterialHandleReachesDrawCall) {
  MeshRenderer renderer;
  renderer.SetMesh(MeshHandle::FromParts(11, 1));
  renderer.SetMaterialHandle(MaterialHandle::FromParts(42, 1));
  EXPECT_TRUE(renderer.HasRenderableSubmesh());
  ASSERT_NE(renderer.GetSubmeshSlot(0), nullptr);
  EXPECT_EQ(renderer.GetSubmeshSlot(0)->material_handle,
            MaterialHandle::FromParts(42, 1));
}

TEST(MeshRendererShadowTest, ShadowCastingStateReachesEachDrawSlot) {
  MeshRenderer renderer;
  renderer.SetMesh(MeshHandle::FromParts(11, 1));
  renderer.SetMaterialHandle(MaterialHandle::FromParts(42, 1));
  EXPECT_TRUE(renderer.GetCastsShadow());

  renderer.SetCastsShadow(false);
  EXPECT_FALSE(renderer.GetCastsShadow());
  ASSERT_NE(renderer.GetSubmeshSlot(0), nullptr);
  EXPECT_FALSE(renderer.GetSubmeshSlot(0)->casts_shadow);

  renderer.SetSubmeshCount(2);
  renderer.SetSubmeshMaterialHandle(1, MaterialHandle::FromParts(43, 1));
  renderer.SetSubmeshCastsShadow(1, true);
  ASSERT_NE(renderer.GetSubmeshSlot(1), nullptr);
  EXPECT_TRUE(renderer.GetSubmeshSlot(1)->casts_shadow);
}

TEST(SceneExtractionTest, OneMeshRendererExtractsMultipleSubmeshesWithOneTransform) {
  Scene scene;
  SceneNode *node = scene.CreateNodeForSetup("MultiSubmesh");
  node->GetTransform().SetPosition(Vec3(2.0f, 3.0f, 4.0f));
  MeshRenderer *renderer = node->AddComponent<MeshRenderer>();
  renderer->SetMesh(MeshHandle::FromParts(11, 1));
  renderer->SetSubmeshCount(2);
  renderer->SetSubmeshIndex(0, 1);
  renderer->SetSubmeshMaterialHandle(0, MaterialHandle::FromParts(41, 1));
  renderer->SetSubmeshIndex(1, 3);
  renderer->SetSubmeshMaterialHandle(1, MaterialHandle::FromParts(43, 1));

  scene.Update(0.0f);
  RenderFrameData frame_data;
  scene.BuildRenderFrameData(&frame_data);

  ASSERT_EQ(frame_data.draws.size(), 2u);
  EXPECT_EQ(frame_data.draws[0].mesh, MeshHandle::FromParts(11, 1));
  EXPECT_EQ(frame_data.draws[1].mesh, MeshHandle::FromParts(11, 1));
  EXPECT_EQ(frame_data.draws[0].submesh_index, 1u);
  EXPECT_EQ(frame_data.draws[1].submesh_index, 3u);
  EXPECT_EQ(frame_data.draws[0].material_handle,
            MaterialHandle::FromParts(41, 1));
  EXPECT_EQ(frame_data.draws[1].material_handle,
            MaterialHandle::FromParts(43, 1));
  EXPECT_EQ(frame_data.draws[0].model_matrix,
            frame_data.draws[1].model_matrix);
  EXPECT_EQ(Vec3(frame_data.draws[0].model_matrix[3]),
            Vec3(2.0f, 3.0f, 4.0f));
}

TEST(SceneExtractionTest, CachedBuiltinsPreserveFrameDataSemantics) {
  Scene scene;
  SceneNode *light_node = scene.CreateNodeForSetup("Light");
  light_node->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
  LightComponent *light =
      light_node->AddComponent<LightComponent>(LightComponentType::Point);

  SceneNode *mesh_node = scene.CreateNodeForSetup("Mesh");
  MeshRenderer *mesh = mesh_node->AddComponent<MeshRenderer>();
  ASSERT_EQ(mesh_node->GetComponent<MeshRenderer>(), mesh);
  mesh->SetMesh(MeshHandle::FromParts(11, 1));
  mesh->SetMaterialHandle(MaterialHandle::FromParts(42, 1));

  RenderFrameData frame_data;
  frame_data.draws.push_back({});
  scene.Update(0.0f);
  scene.BuildRenderFrameData(&frame_data);

  ASSERT_EQ(frame_data.point_lights.size(), 1u);
  EXPECT_EQ(frame_data.point_lights.front().position,
            Vec3(1.0f, 2.0f, 3.0f));
  ASSERT_EQ(frame_data.draws.size(), 1u);
  EXPECT_EQ(frame_data.draws.front().mesh, MeshHandle::FromParts(11, 1));
  EXPECT_EQ(frame_data.draws.front().material_handle,
            MaterialHandle::FromParts(42, 1));

  light->SetEnabled(false);
  mesh_node->SetVisible(false);
  scene.BuildRenderFrameData(&frame_data);
  EXPECT_TRUE(frame_data.point_lights.empty());
  EXPECT_TRUE(frame_data.draws.empty());
}

TEST(SceneExtractionTest, CachedCameraCreatesRenderView) {
  Scene scene;
  SceneNode *camera_node = scene.CreateNodeForSetup("Camera");
  CameraComponent *camera = camera_node->AddComponent<CameraComponent>();
  camera->SetPerspective(Radians(60.0f), 1.0f, 0.1f, 100.0f);

  scene.UpdateActiveCameraRenderView(1600, 900, 2.0f);

  ASSERT_EQ(scene.GetRenderViews().size(), 1u);
  EXPECT_FLOAT_EQ(scene.GetRenderViews().front().frame.time, 2.0f);
  EXPECT_FLOAT_EQ(camera->GetConfig().aspect_ratio, 1.0f);
}

TEST(SceneHierarchyTest, AddNodeReparentsNestedNodeToSceneRoot) {
  Scene scene;
  SceneNode *parent = scene.CreateNodeForSetup("Parent");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  parent->AddChild(child);

  ASSERT_EQ(RootNodeCount(scene), 1u);
  ASSERT_EQ(ChildCount(*parent), 1u);

  scene.AddNode(child);

  EXPECT_EQ(RootNodeCount(scene), 2u);
  EXPECT_EQ(ChildCount(*parent), 0u);
  EXPECT_EQ(child->GetParent(), nullptr);
  EXPECT_EQ(child->GetTransform().GetParent(), nullptr);
  EXPECT_EQ(scene.FindNodeByName("Child"), child);
  EXPECT_EQ(scene.GetNodeCount(), 2u);
}

TEST(SceneHierarchyTest, DetachNodeCanDetachNestedNodeWithoutDestroyingIt) {
  Scene scene;
  SceneNode *parent = scene.CreateNodeForSetup("Parent");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  const SceneNodeHandle child_handle = child->GetHandle();
  parent->AddChild(child);

  ASSERT_EQ(scene.GetNodeCount(), 2u);
  ASSERT_EQ(ChildCount(*parent), 1u);

  SceneNode *detached = scene.DetachNode(child);

  ASSERT_NE(detached, nullptr);
  EXPECT_TRUE(scene.IsNodeHandleValid(child_handle));
  EXPECT_EQ(scene.GetNode(child_handle), detached);
  EXPECT_EQ(detached->GetName(), "Child");
  EXPECT_EQ(detached->GetParent(), nullptr);
  EXPECT_EQ(detached->GetTransform().GetParent(), nullptr);
  EXPECT_EQ(ChildCount(*parent), 0u);
  EXPECT_EQ(scene.GetNodeCount(), 1u);
  EXPECT_EQ(scene.FindNodeByName("Child"), nullptr);

  scene.AddNode(detached);

  EXPECT_EQ(RootNodeCount(scene), 2u);
  EXPECT_EQ(scene.GetNodeCount(), 2u);
  EXPECT_EQ(scene.FindNodeByName("Child"), detached);
}

TEST(SceneHierarchyTest, HandleApisCanDetachAddAndRemoveNodes) {
  Scene scene;
  const SceneNodeHandle parent_handle = scene.CreateNode("Parent");
  const SceneNodeHandle child_handle = scene.CreateNode("Child");
  SceneNode *parent = scene.GetNode(parent_handle);
  SceneNode *child = scene.GetNode(child_handle);
  ASSERT_NE(parent, nullptr);
  ASSERT_NE(child, nullptr);

  parent->AddChild(child);
  ASSERT_EQ(RootNodeCount(scene), 1u);
  ASSERT_EQ(scene.GetNodeCount(), 2u);

  const SceneNodeHandle detached_handle = scene.DetachNode(child_handle);

  EXPECT_EQ(detached_handle, child_handle);
  EXPECT_TRUE(scene.IsNodeHandleValid(child_handle));
  EXPECT_EQ(scene.GetNodeCount(), 1u);
  EXPECT_EQ(scene.FindNodeByName("Child"), nullptr);

  scene.AddNode(detached_handle);

  EXPECT_EQ(RootNodeCount(scene), 2u);
  EXPECT_EQ(scene.GetNodeCount(), 2u);
  EXPECT_EQ(scene.FindNodeByName("Child"), child);

  EXPECT_TRUE(scene.RemoveNode(child_handle));
  EXPECT_FALSE(scene.IsNodeHandleValid(child_handle));
  EXPECT_EQ(scene.GetNode(child_handle), nullptr);
}

TEST(SceneHierarchyTest, HandlesInvalidateOnRemoveAndDoNotReviveOnSlotReuse) {
  Scene scene;
  SceneNode *node = scene.CreateNodeForSetup("Node");
  const SceneNodeHandle old_handle = node->GetHandle();

  ASSERT_TRUE(scene.IsNodeHandleValid(old_handle));
  ASSERT_EQ(scene.GetNode(old_handle), node);

  EXPECT_TRUE(scene.RemoveNode(node));
  EXPECT_FALSE(scene.IsNodeHandleValid(old_handle));
  EXPECT_EQ(scene.GetNode(old_handle), nullptr);

  SceneNode *replacement = scene.CreateNodeForSetup("Replacement");
  const SceneNodeHandle new_handle = replacement->GetHandle();

  EXPECT_EQ(new_handle.index, old_handle.index);
  EXPECT_NE(new_handle.generation, old_handle.generation);
  EXPECT_EQ(scene.GetNode(old_handle), nullptr);
  EXPECT_EQ(scene.GetNode(new_handle), replacement);
}

TEST(SceneHierarchyTest, HandlesInvalidateOnClear) {
  Scene scene;
  const SceneNodeHandle first = scene.CreateNode("First");
  const SceneNodeHandle second = scene.CreateNode("Second");

  ASSERT_TRUE(scene.IsNodeHandleValid(first));
  ASSERT_TRUE(scene.IsNodeHandleValid(second));

  scene.Clear();

  EXPECT_FALSE(scene.IsNodeHandleValid(first));
  EXPECT_FALSE(scene.IsNodeHandleValid(second));
  EXPECT_EQ(scene.GetNode(first), nullptr);
  EXPECT_EQ(scene.GetNode(second), nullptr);
}

TEST(SceneHierarchyTest, LightHelpersUseGenerationCheckedNodeHandles) {
  Scene scene;
  const SceneNodeHandle light_handle =
      scene.CreateLight("KeyLight", LightComponentType::Directional);

  ASSERT_TRUE(light_handle);
  LightComponent *light = scene.GetLight(light_handle);
  ASSERT_NE(light, nullptr);
  EXPECT_EQ(light->GetType(), LightComponentType::Directional);

  const Scene &const_scene = scene;
  EXPECT_EQ(const_scene.GetLight(light_handle), light);

  ASSERT_TRUE(scene.RemoveNode(light_handle));
  EXPECT_EQ(scene.GetLight(light_handle), nullptr);
  EXPECT_EQ(const_scene.GetLight(light_handle), nullptr);
}

TEST(SceneHierarchyTest, UpdateScriptCreationReturnsOwningNodeHandle) {
  Scene scene;
  int update_count = 0;
  const SceneNodeHandle script_handle = scene.CreateUpdateScript(
      "Controller", [&update_count](SceneNode &, float) { ++update_count; });

  ASSERT_TRUE(script_handle);
  EXPECT_NE(scene.GetNode(script_handle), nullptr);

  scene.Update(1.0f / 60.0f);
  EXPECT_EQ(update_count, 1);

  ASSERT_TRUE(scene.RemoveNode(script_handle));
  scene.Update(1.0f / 60.0f);
  EXPECT_EQ(update_count, 1);
}

TEST(SceneHierarchyTest, RemoveNodeRemovesNestedSubtreeFromSceneTraversal) {
  Scene scene;
  SceneNode *root = scene.CreateNodeForSetup("Root");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  SceneNode *grandchild = scene.CreateNodeForSetup("Grandchild");
  child->AddChild(grandchild);
  root->AddChild(child);

  ASSERT_EQ(scene.GetNodeCount(), 3u);

  EXPECT_TRUE(scene.RemoveNode(child));

  EXPECT_EQ(scene.GetNodeCount(), 1u);
  EXPECT_EQ(scene.FindNodeByName("Child"), nullptr);
  EXPECT_EQ(scene.FindNodeByName("Grandchild"), nullptr);
  EXPECT_EQ(ChildCount(*root), 0u);
}

TEST(SceneHierarchyTest, AddNodeIgnoresDuplicateRootNode) {
  Scene scene;
  SceneNode *root = scene.CreateNodeForSetup("Root");

  scene.AddNode(root);
  scene.AddNode(root);

  EXPECT_EQ(RootNodeCount(scene), 1u);
  EXPECT_TRUE(HasRootNode(scene, root));
  EXPECT_EQ(scene.GetNodeCount(), 1u);
}

TEST(SceneHierarchyTest, AddChildRejectsAncestorCycles) {
  Scene scene;
  SceneNode *root = scene.CreateNodeForSetup("Root");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  root->AddChild(child);

  child->AddChild(root);

  ASSERT_EQ(ChildCount(*root), 1u);
  EXPECT_TRUE(HasChild(*root, child));
  EXPECT_EQ(root->GetParent(), nullptr);
  EXPECT_EQ(child->GetParent(), root);
  EXPECT_EQ(scene.GetNodeCount(), 2u);
}

TEST(SceneHierarchyTest, VisitorsEnumerateRootsAndChildren) {
  Scene scene;
  SceneNode *root = scene.CreateNodeForSetup("Root");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  root->AddChild(child);

  size_t root_count = 0;
  scene.ForEachRootNode([&root_count](SceneNode &node) {
    ++root_count;
    node.SetVisible(false);
  });

  size_t const_root_count = 0;
  const Scene &const_scene = scene;
  const_scene.ForEachRootNode([&const_root_count](const SceneNode &node) {
    if (!node.IsVisible()) {
      ++const_root_count;
    }
  });

  size_t child_count = 0;
  root->ForEachChild([&child_count](SceneNode &node) {
    ++child_count;
    node.SetVisible(false);
  });

  size_t const_child_count = 0;
  const SceneNode *const_root = root;
  const_root->ForEachChild([&const_child_count](const SceneNode &node) {
    if (!node.IsVisible()) {
      ++const_child_count;
    }
  });

  EXPECT_EQ(root_count, 1u);
  EXPECT_EQ(const_root_count, 1u);
  EXPECT_EQ(child_count, 1u);
  EXPECT_EQ(const_child_count, 1u);
}

TEST(SceneHierarchyTest, UpdateOnlyTraversesNodesStillAttachedToScene) {
  Scene scene;
  SceneNode *root = scene.CreateNodeForSetup("Root");
  SceneNode *child = scene.CreateNodeForSetup("Child");
  SceneNode *detached = scene.CreateNodeForSetup("Detached");

  int root_updates = 0;
  int child_updates = 0;
  int detached_updates = 0;
  root->SetUpdateCallback([&root_updates](float) { ++root_updates; });
  child->SetUpdateCallback([&child_updates](float) { ++child_updates; });
  detached->SetUpdateCallback(
      [&detached_updates](float) { ++detached_updates; });

  root->AddChild(child);
  root->AddChild(detached);
  SceneNode *detached_owner = scene.DetachNode(detached);

  ASSERT_NE(detached_owner, nullptr);
  scene.Update(1.0f / 60.0f);

  EXPECT_EQ(root_updates, 1);
  EXPECT_EQ(child_updates, 1);
  EXPECT_EQ(detached_updates, 0);
}

} // namespace leisure
