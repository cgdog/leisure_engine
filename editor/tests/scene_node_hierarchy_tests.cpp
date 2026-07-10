#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <memory>

#include <gtest/gtest.h>

namespace leisure {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

size_t RootNodeCount(const Scene& scene) {
    size_t count = 0;
    scene.ForEachRootNode([&count](const SceneNode&) { ++count; });
    return count;
}

size_t ChildCount(const SceneNode& node) {
    size_t count = 0;
    node.ForEachChild([&count](const SceneNode&) { ++count; });
    return count;
}

bool HasRootNode(const Scene& scene, const SceneNode* expected) {
    bool found = false;
    scene.ForEachRootNode([&](const SceneNode& node) {
        found = found || &node == expected;
    });
    return found;
}

}  // namespace

TEST(SceneNodeHierarchyTest, AddChildSyncsTransformParent) {
    auto parent = std::make_unique<SceneNode>("Parent");
    auto child = std::make_unique<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child.get());

    parent->Update(0.0f);

    EXPECT_EQ(child->GetParent(), parent.get());
    EXPECT_EQ(child->GetTransform().GetParent(), &parent->GetTransform());
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(11.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, RemoveChildClearsTransformParent) {
    auto parent = std::make_unique<SceneNode>("Parent");
    auto child = std::make_unique<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child.get());
    parent->Update(0.0f);

    parent->RemoveChild(child.get());
    child->GetTransform().Update();

    EXPECT_EQ(child->GetParent(), nullptr);
    EXPECT_EQ(child->GetTransform().GetParent(), nullptr);
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, DetachChildClearsParentWithoutDestroyingNode) {
    auto parent = std::make_unique<SceneNode>("Parent");
    auto child = std::make_unique<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(3.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child.get());

    SceneNode* detached = parent->DetachChild(child.get());
    ASSERT_NE(detached, nullptr);
    detached->GetTransform().Update();

    EXPECT_EQ(ChildCount(*parent), 0u);
    EXPECT_EQ(detached->GetParent(), nullptr);
    EXPECT_EQ(detached->GetTransform().GetParent(), nullptr);
    ExpectVec3Near(detached->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, ReparentMovesTransformParent) {
    auto first_parent = std::make_unique<SceneNode>("First Parent");
    auto second_parent = std::make_unique<SceneNode>("Second Parent");
    auto child = std::make_unique<SceneNode>("Child");

    first_parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    second_parent->GetTransform().SetPosition(Vec3(-4.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));

    first_parent->AddChild(child.get());
    second_parent->AddChild(child.get());
    second_parent->Update(0.0f);

    EXPECT_EQ(ChildCount(*first_parent), 0u);
    EXPECT_EQ(child->GetParent(), second_parent.get());
    EXPECT_EQ(child->GetTransform().GetParent(),
              &second_parent->GetTransform());
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(-3.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, SceneDetachNodePreservesRootNodeOwnership) {
    Scene scene;
    SceneNode* node = scene.CreateNodeForSetup("Root");
    node->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));

    ASSERT_EQ(RootNodeCount(scene), 1u);
    SceneNode* detached = scene.DetachNode(node);

    ASSERT_NE(detached, nullptr);
    EXPECT_EQ(RootNodeCount(scene), 0u);
    EXPECT_EQ(detached->GetParent(), nullptr);
    ExpectVec3Near(detached->GetTransform().GetLocalPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));

    scene.AddNode(detached);
    EXPECT_EQ(RootNodeCount(scene), 1u);
    EXPECT_TRUE(HasRootNode(scene, detached));
}

}  // namespace leisure
