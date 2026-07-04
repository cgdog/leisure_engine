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

}  // namespace

TEST(SceneNodeHierarchyTest, AddChildSyncsTransformParent) {
    auto parent = std::make_shared<SceneNode>("Parent");
    auto child = std::make_shared<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child);

    parent->Update(0.0f);

    EXPECT_EQ(child->GetParent(), parent.get());
    EXPECT_EQ(child->GetTransform().GetParent(), &parent->GetTransform());
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(11.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, RemoveChildClearsTransformParent) {
    auto parent = std::make_shared<SceneNode>("Parent");
    auto child = std::make_shared<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child);
    parent->Update(0.0f);

    parent->RemoveChild(child.get());
    child->GetTransform().Update();

    EXPECT_EQ(child->GetParent(), nullptr);
    EXPECT_EQ(child->GetTransform().GetParent(), nullptr);
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, DetachChildPreservesNodeOwnership) {
    auto parent = std::make_shared<SceneNode>("Parent");
    auto child = std::make_shared<SceneNode>("Child");

    parent->GetTransform().SetPosition(Vec3(3.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    parent->AddChild(child);
    child.reset();

    std::shared_ptr<SceneNode> detached =
        parent->DetachChild(parent->GetChildren().front().get());
    ASSERT_NE(detached, nullptr);
    detached->GetTransform().Update();

    EXPECT_TRUE(parent->GetChildren().empty());
    EXPECT_EQ(detached->GetParent(), nullptr);
    EXPECT_EQ(detached->GetTransform().GetParent(), nullptr);
    ExpectVec3Near(detached->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, ReparentMovesTransformParent) {
    auto first_parent = std::make_shared<SceneNode>("First Parent");
    auto second_parent = std::make_shared<SceneNode>("Second Parent");
    auto child = std::make_shared<SceneNode>("Child");

    first_parent->GetTransform().SetPosition(Vec3(10.0f, 0.0f, 0.0f));
    second_parent->GetTransform().SetPosition(Vec3(-4.0f, 0.0f, 0.0f));
    child->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));

    first_parent->AddChild(child);
    second_parent->AddChild(child);
    second_parent->Update(0.0f);

    EXPECT_TRUE(first_parent->GetChildren().empty());
    EXPECT_EQ(child->GetParent(), second_parent.get());
    EXPECT_EQ(child->GetTransform().GetParent(),
              &second_parent->GetTransform());
    ExpectVec3Near(child->GetTransform().GetWorldPosition(),
                   Vec3(-3.0f, 2.0f, 3.0f));
}

TEST(SceneNodeHierarchyTest, SceneDetachNodePreservesRootNodeOwnership) {
    Scene scene;
    std::shared_ptr<SceneNode> node = scene.CreateNode("Root");
    node->GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    node.reset();

    ASSERT_EQ(scene.GetRootNodes().size(), 1u);
    std::shared_ptr<SceneNode> detached =
        scene.DetachNode(scene.GetRootNodes().front().get());

    ASSERT_NE(detached, nullptr);
    EXPECT_TRUE(scene.GetRootNodes().empty());
    EXPECT_EQ(detached->GetParent(), nullptr);
    ExpectVec3Near(detached->GetTransform().GetLocalPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));

    scene.AddNode(detached);
    EXPECT_EQ(scene.GetRootNodes().size(), 1u);
    EXPECT_EQ(scene.GetRootNodes().front().get(), detached.get());
}

}  // namespace leisure
