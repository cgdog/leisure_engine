#include "leisure/physics/physics_world.h"

#include "leisure/scene/scene.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#include <Jolt/Core/JobSystemSingleThreaded.h>
#else
#include <Jolt/Core/JobSystemThreadPool.h>
#endif
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/TaperedCylinderShape.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include <leisure/core/logger.h>

namespace leisure {
namespace {

constexpr JPH::ObjectLayer kStaticLayer = 0;
constexpr JPH::ObjectLayer kMovingLayer = 1;
constexpr uint32_t kObjectLayerCount = 2;
constexpr JPH::BroadPhaseLayer kStaticBroadPhaseLayer(0);
constexpr JPH::BroadPhaseLayer kMovingBroadPhaseLayer(1);
constexpr uint32_t kBroadPhaseLayerCount = 2;

std::mutex g_jolt_mutex;
uint32_t g_jolt_users = 0;

void JoltTrace(const char* format, ...) {
    char buffer[1024];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);
    LOG_DEBUG("Jolt: {}", buffer);
}

bool JoltAssertFailed(const char* expression, const char* message,
                      const char* file, uint32_t line) {
    // Release logging may compile out at the configured active level while
    // Jolt still type-checks this callback declaration.
    (void)expression;
    (void)message;
    (void)file;
    (void)line;
    LOG_ERROR("Jolt assertion failed: {} ({}:{}): {}",
                 expression ? expression : "", file ? file : "", line,
                 message ? message : "");
    return true;
}

void AcquireJoltRuntime() {
    std::scoped_lock lock(g_jolt_mutex);
    if (g_jolt_users++ != 0) {
        return;
    }

    JPH::RegisterDefaultAllocator();
    JPH::Trace = JoltTrace;
    JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = JoltAssertFailed;)
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
}

void ReleaseJoltRuntime() {
    std::scoped_lock lock(g_jolt_mutex);
    if (g_jolt_users == 0 || --g_jolt_users != 0) {
        return;
    }

    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
    JPH::Trace = nullptr;
    JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = nullptr;)
}

JPH::Vec3 ToJolt(const Vec3& value) {
    return JPH::Vec3(value.x, value.y, value.z);
}

JPH::RVec3 ToJoltPosition(const Vec3& value) {
    return JPH::RVec3(value.x, value.y, value.z);
}

JPH::Quat ToJolt(const Quat& value) {
    return JPH::Quat(value.x, value.y, value.z, value.w);
}

Vec3 ToGlm(JPH::Vec3Arg value) {
    return Vec3(value.GetX(), value.GetY(), value.GetZ());
}

#ifdef JPH_DOUBLE_PRECISION
Vec3 ToGlm(JPH::RVec3Arg value) {
    return Vec3(
        static_cast<float>(value.GetX()),
        static_cast<float>(value.GetY()),
        static_cast<float>(value.GetZ()));
}
#endif

Quat ToGlm(JPH::QuatArg value) {
    return Normalize(Quat(
        value.GetW(), value.GetX(), value.GetY(), value.GetZ()));
}

JPH::EMotionType ToJoltMotionType(PhysicsMotionType motion_type) {
    switch (motion_type) {
        case PhysicsMotionType::Static:
            return JPH::EMotionType::Static;
        case PhysicsMotionType::Kinematic:
            return JPH::EMotionType::Kinematic;
        case PhysicsMotionType::Dynamic:
            return JPH::EMotionType::Dynamic;
    }
    return JPH::EMotionType::Dynamic;
}

JPH::RefConst<JPH::Shape> CreateJoltShape(const PhysicsShape& shape) {
    switch (shape.type) {
        case PhysicsShapeType::Box:
            return new JPH::BoxShape(ToJolt(Max(
                shape.half_extents, Vec3(0.001f))));
        case PhysicsShapeType::Sphere:
            return new JPH::SphereShape(std::max(shape.radius, 0.001f));
        case PhysicsShapeType::Capsule:
            return new JPH::CapsuleShape(
                std::max(shape.half_height, 0.001f),
                std::max(shape.radius, 0.001f));
        case PhysicsShapeType::Cylinder:
            return new JPH::CylinderShape(
                std::max(shape.half_height, 0.001f),
                std::max(shape.radius, 0.001f));
        case PhysicsShapeType::Cone: {
            JPH::TaperedCylinderShapeSettings settings(
                std::max(shape.half_height, 0.001f), 0.0f,
                std::max(shape.radius, 0.001f), 0.0f);
            auto result = settings.Create();
            if (result.HasError()) {
                LOG_ERROR("Failed to create Jolt cone shape: {}",
                             result.GetError().c_str());
                return nullptr;
            }
            return result.Get();
        }
    }
    return nullptr;
}

}  // namespace

struct PhysicsWorld::Impl {
    struct SceneNodeTarget {
        Scene* scene = nullptr;
        SceneNodeHandle handle;

        static SceneNodeTarget FromNode(SceneNode* node) {
            if (!node || !node->GetScene()) {
                return {};
            }
            return SceneNodeTarget{
                .scene = node->GetScene(),
                .handle = node->GetHandle(),
            };
        }

        SceneNode* Resolve() const {
            return scene ? scene->GetNode(handle) : nullptr;
        }
    };

    struct BodyRecord {
        JPH::BodyID body_id;
        PhysicsMotionType motion_type = PhysicsMotionType::Dynamic;
        SceneNodeTarget node;
    };

    PhysicsWorldConfig config;
    float accumulator = 0.0f;
    PhysicsBodyHandle next_body_handle = 1;
    std::unordered_map<PhysicsBodyHandle, BodyRecord> bodies;
    std::vector<PhysicsCharacterController::Impl*> characters;

    std::unique_ptr<JPH::BroadPhaseLayerInterfaceTable> broad_phase_layers;
    std::unique_ptr<JPH::ObjectLayerPairFilterTable> object_layer_filter;
    std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable>
        object_vs_broad_phase_filter;
    std::unique_ptr<JPH::PhysicsSystem> physics_system;
    std::unique_ptr<JPH::TempAllocatorImpl> temp_allocator;
    std::unique_ptr<JPH::JobSystem> job_system;
    bool runtime_acquired = false;

    ~Impl() { Shutdown(); }

    bool Initialize(const PhysicsWorldConfig& world_config) {
        config = world_config;
        AcquireJoltRuntime();
        runtime_acquired = true;

        broad_phase_layers =
            std::make_unique<JPH::BroadPhaseLayerInterfaceTable>(
                kObjectLayerCount, kBroadPhaseLayerCount);
        broad_phase_layers->MapObjectToBroadPhaseLayer(
            kStaticLayer, kStaticBroadPhaseLayer);
        broad_phase_layers->MapObjectToBroadPhaseLayer(
            kMovingLayer, kMovingBroadPhaseLayer);

        object_layer_filter =
            std::make_unique<JPH::ObjectLayerPairFilterTable>(
                kObjectLayerCount);
        object_layer_filter->EnableCollision(kStaticLayer, kMovingLayer);
        object_layer_filter->EnableCollision(kMovingLayer, kMovingLayer);

        object_vs_broad_phase_filter =
            std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(
                *broad_phase_layers, kBroadPhaseLayerCount,
                *object_layer_filter, kObjectLayerCount);

        physics_system = std::make_unique<JPH::PhysicsSystem>();
        physics_system->Init(
            config.max_bodies, 0, config.max_body_pairs,
            config.max_contact_constraints, *broad_phase_layers,
            *object_vs_broad_phase_filter, *object_layer_filter);
        physics_system->SetGravity(ToJolt(config.gravity));

        temp_allocator = std::make_unique<JPH::TempAllocatorImpl>(
            config.temp_allocator_size);
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
        job_system = std::make_unique<JPH::JobSystemSingleThreaded>(
            JPH::cMaxPhysicsJobs);
#else
        int worker_threads = config.worker_threads;
        if (worker_threads < 0) {
            const unsigned hardware_threads =
                std::thread::hardware_concurrency();
            worker_threads =
                hardware_threads > 1 ? static_cast<int>(hardware_threads - 1)
                                     : 0;
        }
        job_system = std::make_unique<JPH::JobSystemThreadPool>(
            JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, worker_threads);
#endif
        return true;
    }

    void Shutdown();
    void FixedStep(float delta_time);
    void SyncKinematicBodies(float delta_time);
    void SyncDynamicBodies();
};

struct PhysicsCharacterController::Impl {
    PhysicsWorld::Impl* world = nullptr;
    JPH::Ref<JPH::CharacterVirtual> character;
    PhysicsWorld::Impl::SceneNodeTarget node;
    CharacterControllerDesc desc;
    Vec3 move_direction = Vec3(0.0f);
    bool jump_requested = false;

    ~Impl() {
        if (world) {
            std::erase(world->characters, this);
        }
        character = nullptr;
    }

    JPH::Vec3 ComputeStepVelocity(float delta_time) {
        character->UpdateGroundVelocity();
        const JPH::Vec3 up = character->GetUp();
        const JPH::Vec3 current_velocity = character->GetLinearVelocity();
        const JPH::Vec3 current_vertical =
            current_velocity.Dot(up) * up;
        const JPH::Vec3 ground_velocity = character->GetGroundVelocity();
        JPH::Vec3 velocity;

        const bool moving_towards_ground =
            current_vertical.GetY() - ground_velocity.GetY() < 0.1f;
        if (character->GetGroundState() ==
                JPH::CharacterVirtual::EGroundState::OnGround &&
            moving_towards_ground) {
            velocity = ground_velocity;
            if (jump_requested) {
                velocity += desc.jump_speed * up;
            }
        } else {
            velocity = current_vertical;
        }

        velocity += world->physics_system->GetGravity() * delta_time;
        Vec3 movement = move_direction;
        movement.y = 0.0f;
        if (Dot(movement, movement) > 1.0f) {
            movement = Normalize(movement);
        }
        velocity += ToJolt(movement * desc.move_speed);
        return velocity;
    }

    void UpdateNodeTransform() {
        if (SceneNode* scene_node = node.Resolve()) {
            const Vec3 feet_position =
                ToGlm(character->GetPosition());
            scene_node->GetTransform().SetPosition(
                feet_position +
                Vec3(0.0f, 0.5f * desc.height + desc.radius, 0.0f));
            scene_node->GetTransform().SetRotation(
                ToGlm(character->GetRotation()));
        }
    }

    void FixedStep(float delta_time) {
        if (!world || !character) {
            return;
        }

        character->SetLinearVelocity(ComputeStepVelocity(delta_time));

        JPH::CharacterVirtual::ExtendedUpdateSettings update_settings;
        update_settings.mWalkStairsStepUp =
            JPH::Vec3(0.0f, desc.step_height, 0.0f);
        update_settings.mStickToFloorStepDown =
            JPH::Vec3(0.0f, -desc.stick_to_floor_distance, 0.0f);
        character->ExtendedUpdate(
            delta_time, world->physics_system->GetGravity(),
            update_settings,
            world->physics_system->GetDefaultBroadPhaseLayerFilter(
                kMovingLayer),
            world->physics_system->GetDefaultLayerFilter(kMovingLayer),
            {}, {}, *world->temp_allocator);
        jump_requested = false;
        UpdateNodeTransform();
    }

};

void PhysicsWorld::Impl::Shutdown() {
    if (!runtime_acquired) {
        return;
    }

    for (PhysicsCharacterController::Impl* character : characters) {
        character->character = nullptr;
        character->world = nullptr;
    }
    characters.clear();

    if (physics_system) {
        JPH::BodyInterface& body_interface =
            physics_system->GetBodyInterface();
        for (const auto& [handle, record] : bodies) {
            (void)handle;
            body_interface.RemoveBody(record.body_id);
            body_interface.DestroyBody(record.body_id);
        }
    }
    bodies.clear();

    job_system.reset();
    temp_allocator.reset();
    physics_system.reset();
    object_vs_broad_phase_filter.reset();
    object_layer_filter.reset();
    broad_phase_layers.reset();

    ReleaseJoltRuntime();
    runtime_acquired = false;
}

void PhysicsWorld::Impl::SyncKinematicBodies(float delta_time) {
    JPH::BodyInterface& body_interface =
        physics_system->GetBodyInterface();
    for (const auto& [handle, record] : bodies) {
        (void)handle;
        if (record.motion_type != PhysicsMotionType::Kinematic) {
            continue;
        }
        if (SceneNode* node = record.node.Resolve()) {
            node->GetTransform().Update();
            body_interface.MoveKinematic(
                record.body_id,
                ToJoltPosition(node->GetTransform().GetWorldPosition()),
                ToJolt(node->GetTransform().GetWorldRotation()),
                delta_time);
        }
    }
}

void PhysicsWorld::Impl::SyncDynamicBodies() {
    const JPH::BodyInterface& body_interface =
        physics_system->GetBodyInterface();
    for (const auto& [handle, record] : bodies) {
        (void)handle;
        if (record.motion_type != PhysicsMotionType::Dynamic) {
            continue;
        }
        if (SceneNode* node = record.node.Resolve()) {
            JPH::RVec3 position;
            JPH::Quat rotation;
            body_interface.GetPositionAndRotation(
                record.body_id, position, rotation);
            node->GetTransform().SetPosition(ToGlm(position));
            node->GetTransform().SetRotation(ToGlm(rotation));
        }
    }
}

void PhysicsWorld::Impl::FixedStep(float delta_time) {
    SyncKinematicBodies(delta_time);
    for (PhysicsCharacterController::Impl* character : characters) {
        character->FixedStep(delta_time);
    }
    physics_system->Update(
        delta_time, 1, temp_allocator.get(), job_system.get());
    SyncDynamicBodies();
}

PhysicsWorld::PhysicsWorld() = default;
PhysicsWorld::~PhysicsWorld() = default;

bool PhysicsWorld::Initialize(const PhysicsWorldConfig& config) {
    Shutdown();
    impl_ = std::make_unique<Impl>();
    if (!impl_->Initialize(config)) {
        impl_.reset();
        return false;
    }
    return true;
}

void PhysicsWorld::Shutdown() {
    impl_.reset();
}

bool PhysicsWorld::IsInitialized() const {
    return impl_ && impl_->physics_system;
}

void PhysicsWorld::Update(float delta_time) {
    if (!IsInitialized() || delta_time <= 0.0f) {
        return;
    }
    const float fixed_time_step =
        std::max(impl_->config.fixed_time_step, 0.0001f);
    const float maximum_accumulation =
        fixed_time_step * std::max(1u, impl_->config.max_sub_steps);
    impl_->accumulator = std::min(
        impl_->accumulator + delta_time, maximum_accumulation);
    while (impl_->accumulator >= fixed_time_step) {
        impl_->FixedStep(fixed_time_step);
        impl_->accumulator -= fixed_time_step;
    }
}

void PhysicsWorld::Step(float fixed_delta_time) {
    if (IsInitialized() && fixed_delta_time > 0.0f) {
        impl_->FixedStep(fixed_delta_time);
    }
}

PhysicsBodyHandle PhysicsWorld::CreateBody(
    const PhysicsBodyDesc& desc, SceneNode* node) {
    if (!IsInitialized()) {
        return kInvalidPhysicsBody;
    }
    const JPH::RefConst<JPH::Shape> shape = CreateJoltShape(desc.shape);
    if (!shape) {
        return kInvalidPhysicsBody;
    }

    const JPH::ObjectLayer layer =
        desc.motion_type == PhysicsMotionType::Static ?
        kStaticLayer : kMovingLayer;
    JPH::BodyCreationSettings settings(
        shape, ToJoltPosition(desc.transform.position),
        ToJolt(desc.transform.rotation), ToJoltMotionType(desc.motion_type),
        layer);
    settings.mLinearVelocity = ToJolt(desc.linear_velocity);
    settings.mAngularVelocity = ToJolt(desc.angular_velocity);
    settings.mFriction = desc.friction;
    settings.mRestitution = desc.restitution;
    settings.mLinearDamping = desc.linear_damping;
    settings.mAngularDamping = desc.angular_damping;
    settings.mGravityFactor = desc.gravity_factor;
    settings.mAllowSleeping = desc.allow_sleeping;
    settings.mMotionQuality = desc.continuous_collision ?
        JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    if (desc.mass > 0.0f &&
        desc.motion_type != PhysicsMotionType::Static) {
        settings.mOverrideMassProperties =
            JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = desc.mass;
    }

    JPH::BodyInterface& body_interface =
        impl_->physics_system->GetBodyInterface();
    const JPH::BodyID body_id = body_interface.CreateAndAddBody(
        settings,
        desc.motion_type == PhysicsMotionType::Dynamic ?
        JPH::EActivation::Activate : JPH::EActivation::DontActivate);
    if (body_id.IsInvalid()) {
        LOG_ERROR("Jolt failed to create physics body");
        return kInvalidPhysicsBody;
    }

    const PhysicsBodyHandle handle = impl_->next_body_handle++;
    impl_->bodies.emplace(handle, Impl::BodyRecord{
        .body_id = body_id,
        .motion_type = desc.motion_type,
        .node = Impl::SceneNodeTarget::FromNode(node),
    });
    return handle;
}

void PhysicsWorld::DestroyBody(PhysicsBodyHandle body) {
    if (!IsInitialized()) {
        return;
    }
    const auto it = impl_->bodies.find(body);
    if (it == impl_->bodies.end()) {
        return;
    }
    JPH::BodyInterface& body_interface =
        impl_->physics_system->GetBodyInterface();
    body_interface.RemoveBody(it->second.body_id);
    body_interface.DestroyBody(it->second.body_id);
    impl_->bodies.erase(it);
}

bool PhysicsWorld::IsBodyValid(PhysicsBodyHandle body) const {
    return IsInitialized() && impl_->bodies.contains(body);
}

PhysicsTransform PhysicsWorld::GetBodyTransform(
    PhysicsBodyHandle body) const {
    PhysicsTransform transform;
    if (!IsBodyValid(body)) {
        return transform;
    }
    JPH::RVec3 position;
    JPH::Quat rotation;
    impl_->physics_system->GetBodyInterface().GetPositionAndRotation(
        impl_->bodies.at(body).body_id, position, rotation);
    transform.position = ToGlm(position);
    transform.rotation = ToGlm(rotation);
    return transform;
}

void PhysicsWorld::SetBodyTransform(
    PhysicsBodyHandle body, const PhysicsTransform& transform,
    bool activate) {
    if (!IsBodyValid(body)) {
        return;
    }
    impl_->physics_system->GetBodyInterface().SetPositionAndRotation(
        impl_->bodies.at(body).body_id,
        ToJoltPosition(transform.position), ToJolt(transform.rotation),
        activate ? JPH::EActivation::Activate :
                   JPH::EActivation::DontActivate);
}

Vec3 PhysicsWorld::GetLinearVelocity(
    PhysicsBodyHandle body) const {
    if (!IsBodyValid(body)) {
        return Vec3(0.0f);
    }
    return ToGlm(impl_->physics_system->GetBodyInterface().GetLinearVelocity(
        impl_->bodies.at(body).body_id));
}

void PhysicsWorld::SetLinearVelocity(
    PhysicsBodyHandle body, const Vec3& velocity) {
    if (IsBodyValid(body)) {
        impl_->physics_system->GetBodyInterface().SetLinearVelocity(
            impl_->bodies.at(body).body_id, ToJolt(velocity));
    }
}

void PhysicsWorld::AddImpulse(
    PhysicsBodyHandle body, const Vec3& impulse) {
    if (IsBodyValid(body)) {
        impl_->physics_system->GetBodyInterface().AddImpulse(
            impl_->bodies.at(body).body_id, ToJolt(impulse));
    }
}

void PhysicsWorld::SetGravity(const Vec3& gravity) {
    if (IsInitialized()) {
        impl_->config.gravity = gravity;
        impl_->physics_system->SetGravity(ToJolt(gravity));
    }
}

Vec3 PhysicsWorld::GetGravity() const {
    return IsInitialized() ?
        ToGlm(impl_->physics_system->GetGravity()) : Vec3(0.0f);
}

void PhysicsWorld::OptimizeBroadPhase() {
    if (IsInitialized()) {
        impl_->physics_system->OptimizeBroadPhase();
    }
}

std::unique_ptr<PhysicsCharacterController>
PhysicsWorld::CreateCharacterController(
    const CharacterControllerDesc& desc,
    SceneNode* node) {
    if (!IsInitialized()) {
        return nullptr;
    }

    JPH::RotatedTranslatedShapeSettings shape_settings(
        JPH::Vec3(
            0.0f, 0.5f * desc.height + desc.radius, 0.0f),
        JPH::Quat::sIdentity(),
        new JPH::CapsuleShape(0.5f * desc.height, desc.radius));
    auto shape_result = shape_settings.Create();
    if (shape_result.HasError()) {
        LOG_ERROR("Failed to create character shape: {}",
                     shape_result.GetError().c_str());
        return nullptr;
    }

    JPH::Ref<JPH::CharacterVirtualSettings> settings =
        new JPH::CharacterVirtualSettings();
    settings->mShape = shape_result.Get();
    settings->mMass = desc.mass;
    settings->mMaxStrength = desc.max_strength;
    settings->mMaxSlopeAngle = desc.max_slope_angle;
    settings->mSupportingVolume =
        JPH::Plane(JPH::Vec3::sAxisY(), -desc.radius);
    settings->mEnhancedInternalEdgeRemoval = true;

    auto controller_impl =
        std::make_unique<PhysicsCharacterController::Impl>();
    controller_impl->world = impl_.get();
    controller_impl->node = Impl::SceneNodeTarget::FromNode(node);
    controller_impl->desc = desc;
    controller_impl->character = new JPH::CharacterVirtual(
        settings, ToJoltPosition(desc.position), JPH::Quat::sIdentity(),
        impl_->physics_system.get());
    impl_->characters.push_back(controller_impl.get());

    return std::unique_ptr<PhysicsCharacterController>(
        new PhysicsCharacterController(std::move(controller_impl)));
}

PhysicsCharacterController::PhysicsCharacterController(
    std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {
}

PhysicsCharacterController::~PhysicsCharacterController() = default;

void PhysicsCharacterController::SetMoveDirection(
    const Vec3& direction) {
    if (impl_) {
        impl_->move_direction = direction;
    }
}

void PhysicsCharacterController::Jump() {
    if (impl_) {
        impl_->jump_requested = true;
    }
}

void PhysicsCharacterController::Teleport(const Vec3& position) {
    if (impl_ && impl_->character) {
        impl_->character->SetPosition(ToJoltPosition(position));
    }
}

Vec3 PhysicsCharacterController::GetPosition() const {
    return impl_ && impl_->character ?
        ToGlm(impl_->character->GetPosition()) : Vec3(0.0f);
}

Vec3 PhysicsCharacterController::GetVelocity() const {
    return impl_ && impl_->character ?
        ToGlm(impl_->character->GetLinearVelocity()) : Vec3(0.0f);
}

bool PhysicsCharacterController::IsGrounded() const {
    return impl_ && impl_->character && impl_->character->IsSupported();
}

}  // namespace leisure
