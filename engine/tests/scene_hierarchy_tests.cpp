#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <memory>

#include <gtest/gtest.h>

namespace leisure {
namespace {

std::shared_ptr<SceneNode> AddChildAndDropExternalReference(
    const std::shared_ptr<SceneNode>& parent,
    const std::string& child_name) {
    auto child = std::make_shared<SceneNode>(child_name);
    parent->AddChild(child);
    return child;
}

}  // namespace

TEST(SceneHierarchyTest, AddNodeReparentsNestedNodeToSceneRoot) {
    Scene scene;
    auto parent = scene.CreateNode("Parent");
    auto child = std::make_shared<SceneNode>("Child");
    parent->AddChild(child);

    ASSERT_EQ(scene.GetRootNodes().size(), 1u);
    ASSERT_EQ(parent->GetChildren().size(), 1u);

    scene.AddNode(child);

    EXPECT_EQ(scene.GetRootNodes().size(), 2u);
    EXPECT_TRUE(parent->GetChildren().empty());
    EXPECT_EQ(child->GetParent(), nullptr);
    EXPECT_EQ(child->GetTransform().GetParent(), nullptr);
    EXPECT_EQ(scene.FindNodeByName("Child"), child.get());
    EXPECT_EQ(scene.GetNodeCount(), 2u);
}

TEST(SceneHierarchyTest, DetachNodeCanDetachNestedNodeWithoutDestroyingIt) {
    Scene scene;
    auto parent = scene.CreateNode("Parent");
    auto child = AddChildAndDropExternalReference(parent, "Child");
    child.reset();

    ASSERT_EQ(scene.GetNodeCount(), 2u);
    ASSERT_EQ(parent->GetChildren().size(), 1u);

    std::shared_ptr<SceneNode> detached =
        scene.DetachNode(parent->GetChildren().front().get());

    ASSERT_NE(detached, nullptr);
    EXPECT_EQ(detached->GetName(), "Child");
    EXPECT_EQ(detached->GetParent(), nullptr);
    EXPECT_EQ(detached->GetTransform().GetParent(), nullptr);
    EXPECT_TRUE(parent->GetChildren().empty());
    EXPECT_EQ(scene.GetNodeCount(), 1u);
    EXPECT_EQ(scene.FindNodeByName("Child"), nullptr);

    scene.AddNode(detached);

    EXPECT_EQ(scene.GetRootNodes().size(), 2u);
    EXPECT_EQ(scene.GetNodeCount(), 2u);
    EXPECT_EQ(scene.FindNodeByName("Child"), detached.get());
}

TEST(SceneHierarchyTest, RemoveNodeRemovesNestedSubtreeFromSceneTraversal) {
    Scene scene;
    auto root = scene.CreateNode("Root");
    auto child = std::make_shared<SceneNode>("Child");
    auto grandchild = std::make_shared<SceneNode>("Grandchild");
    child->AddChild(grandchild);
    root->AddChild(child);

    ASSERT_EQ(scene.GetNodeCount(), 3u);

    EXPECT_TRUE(scene.RemoveNode(child.get()));

    EXPECT_EQ(scene.GetNodeCount(), 1u);
    EXPECT_EQ(scene.FindNodeByName("Child"), nullptr);
    EXPECT_EQ(scene.FindNodeByName("Grandchild"), nullptr);
    EXPECT_TRUE(root->GetChildren().empty());
    EXPECT_EQ(child->GetParent(), nullptr);
    EXPECT_EQ(child->GetTransform().GetParent(), nullptr);
    EXPECT_EQ(child->GetChildren().size(), 1u);
}

TEST(SceneHierarchyTest, AddNodeIgnoresDuplicateRootNode) {
    Scene scene;
    auto root = scene.CreateNode("Root");

    scene.AddNode(root);
    scene.AddNode(root);

    EXPECT_EQ(scene.GetRootNodes().size(), 1u);
    EXPECT_EQ(scene.GetRootNodes().front().get(), root.get());
    EXPECT_EQ(scene.GetNodeCount(), 1u);
}

TEST(SceneHierarchyTest, UpdateOnlyTraversesNodesStillAttachedToScene) {
    Scene scene;
    auto root = scene.CreateNode("Root");
    auto child = std::make_shared<SceneNode>("Child");
    auto detached = std::make_shared<SceneNode>("Detached");

    int root_updates = 0;
    int child_updates = 0;
    int detached_updates = 0;
    root->SetUpdateCallback([&root_updates](float) { ++root_updates; });
    child->SetUpdateCallback([&child_updates](float) { ++child_updates; });
    detached->SetUpdateCallback(
        [&detached_updates](float) { ++detached_updates; });

    root->AddChild(child);
    root->AddChild(detached);
    std::shared_ptr<SceneNode> detached_owner = scene.DetachNode(detached.get());

    ASSERT_NE(detached_owner, nullptr);
    scene.Update(1.0f / 60.0f);

    EXPECT_EQ(root_updates, 1);
    EXPECT_EQ(child_updates, 1);
    EXPECT_EQ(detached_updates, 0);
}

}  // namespace leisure
