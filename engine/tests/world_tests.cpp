#include <leisure/core/world.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/scene.h>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(WorldTest, OwnsSceneClockAndReusableRenderSnapshot) {
    World world;
    EXPECT_FALSE(world.IsInitialized());
    EXPECT_EQ(world.GetScene(), nullptr);
    EXPECT_TRUE(world.Initialize());

    Scene* scene = world.GetScene();
    ASSERT_NE(scene, nullptr);
    scene->CreateNodeForSetup("owned-by-world");

    RenderFrameData* before = &world.GetRenderFrameData();
    RenderFrameData& extracted = world.UpdateAndExtract({.delta_time = 0.25f});
    EXPECT_EQ(&extracted, before);
    EXPECT_FLOAT_EQ(world.GetElapsedTime(), 0.25f);
    EXPECT_EQ(scene->GetNodeCount(), 1u);

    world.Shutdown();
    world.Shutdown();
    EXPECT_FALSE(world.IsInitialized());
    EXPECT_EQ(world.GetScene(), nullptr);
    EXPECT_FLOAT_EQ(world.GetElapsedTime(), 0.0f);
}

TEST(WorldTest, InstancesKeepSceneTimeAndSnapshotStateIsolated) {
    World first;
    World second;
    ASSERT_TRUE(first.Initialize());
    ASSERT_TRUE(second.Initialize());

    first.GetScene()->CreateNodeForSetup("first-only");
    first.UpdateAndExtract({.delta_time = 0.5f});
    second.UpdateAndExtract({.delta_time = 0.125f});

    EXPECT_EQ(first.GetScene()->GetNodeCount(), 1u);
    EXPECT_EQ(second.GetScene()->GetNodeCount(), 0u);
    EXPECT_FLOAT_EQ(first.GetElapsedTime(), 0.5f);
    EXPECT_FLOAT_EQ(second.GetElapsedTime(), 0.125f);
    EXPECT_NE(&first.GetRenderFrameData(), &second.GetRenderFrameData());
}

TEST(WorldTest, PhysicsControlsAreSafeWhenPhysicsIsDisabled) {
    World world;
    ASSERT_TRUE(world.Initialize());
    EXPECT_EQ(world.GetPhysicsWorld(), nullptr);

    world.SetPhysicsPaused(true);
    EXPECT_TRUE(world.IsPhysicsPaused());
    world.StepPhysicsOnce();
    world.AdvancePhysics(1.0f);
    world.SetPhysicsPaused(false);
    EXPECT_FALSE(world.IsPhysicsPaused());
}

}  // namespace
}  // namespace leisure
