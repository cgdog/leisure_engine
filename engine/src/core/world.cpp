#include "leisure/core/world.h"

#include "core/frame_scheduler.h"
#include "leisure/physics/physics_world.h"
#include "leisure/render/frame_data.h"
#include "leisure/scene/scene.h"

#include <algorithm>

namespace leisure {

struct World::Impl {
    WorldConfig config;
    std::unique_ptr<Scene> scene;
    std::unique_ptr<PhysicsWorld> physics;
    RenderFrameData render_frame_data;
    bool physics_paused = false;
    uint32_t physics_step_requests = 0;
    FrameFixedStepState physics_fixed_step;
    float elapsed_time = 0.0f;
    bool initialized = false;
};

World::World() : impl_(std::make_unique<Impl>()) {}

World::~World() { Shutdown(); }

bool World::Initialize(const WorldConfig& config) {
    if (impl_->initialized) {
        return false;
    }

    impl_->config = config;
    impl_->scene = std::make_unique<Scene>();
    if (config.enable_physics) {
        impl_->physics = std::make_unique<PhysicsWorld>();
        if (!impl_->physics->Initialize(config.physics)) {
            impl_->physics.reset();
            impl_->scene.reset();
            return false;
        }
    }

    impl_->render_frame_data = RenderFrameData{};
    impl_->physics_paused = false;
    impl_->physics_step_requests = 0;
    impl_->physics_fixed_step = {};
    impl_->elapsed_time = 0.0f;
    impl_->initialized = true;
    return true;
}

void World::Shutdown() {
    if (impl_->physics) {
        impl_->physics->Shutdown();
        impl_->physics.reset();
    }
    if (impl_->scene) {
        impl_->scene->Clear();
        impl_->scene.reset();
    }
    impl_->render_frame_data = RenderFrameData{};
    impl_->physics_paused = false;
    impl_->physics_step_requests = 0;
    impl_->physics_fixed_step = {};
    impl_->elapsed_time = 0.0f;
    impl_->initialized = false;
}

bool World::IsInitialized() const { return impl_->initialized; }

Scene* World::GetScene() { return impl_->scene.get(); }

const Scene* World::GetScene() const { return impl_->scene.get(); }

PhysicsWorld* World::GetPhysicsWorld() { return impl_->physics.get(); }

const PhysicsWorld* World::GetPhysicsWorld() const {
    return impl_->physics.get();
}

void World::SetPhysicsPaused(bool paused) {
    impl_->physics_paused = paused;
    if (!paused) {
        impl_->physics_step_requests = 0;
    }
}

bool World::IsPhysicsPaused() const { return impl_->physics_paused; }

void World::StepPhysicsOnce() {
    if (impl_->physics) {
        ++impl_->physics_step_requests;
    }
}

void World::AdvancePhysics(float delta_time) {
    if (!impl_->physics) {
        return;
    }

    FrameFixedStepPolicy policy;
    policy.fixed_time_step = impl_->config.physics.fixed_time_step;
    policy.max_steps_per_frame = impl_->config.physics.max_sub_steps;
    const FrameFixedStepPlan plan = PlanFixedSteps(
        &impl_->physics_fixed_step,
        FrameFixedStepPlanRequest{
            .delta_time = delta_time,
            .manual_step_requests = impl_->physics_step_requests,
            .automatic_enabled = !impl_->physics_paused,
            .policy = policy,
        });
    impl_->physics_step_requests = plan.remaining_manual_step_requests;
    for (uint32_t step = 0; step < plan.step_count; ++step) {
        impl_->physics->Step(plan.fixed_delta_time);
    }
}

RenderFrameData& World::UpdateAndExtract(
    const WorldUpdateContext& context) {
    if (!impl_->scene) {
        impl_->render_frame_data = RenderFrameData{};
        return impl_->render_frame_data;
    }

    impl_->elapsed_time += std::max(context.delta_time, 0.0f);
    impl_->scene->Update(context.delta_time);
    if (context.render_width > 0 && context.render_height > 0) {
        impl_->scene->UpdateActiveCameraRenderView(
            context.render_width, context.render_height, impl_->elapsed_time);
    }
    impl_->scene->BuildRenderFrameData(&impl_->render_frame_data);
    return impl_->render_frame_data;
}

RenderFrameData& World::GetRenderFrameData() {
    return impl_->render_frame_data;
}

const RenderFrameData& World::GetRenderFrameData() const {
    return impl_->render_frame_data;
}

float World::GetElapsedTime() const { return impl_->elapsed_time; }

}  // namespace leisure
