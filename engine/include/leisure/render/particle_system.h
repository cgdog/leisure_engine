#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "leisure/math/math.h"
#include "leisure/render/frame_data.h"
#include "leisure/render/handles.h"
#include "leisure/render/renderer.h"

namespace leisure {

class RenderGraph;

/** Inclusive minimum/maximum range sampled by particle initialization. */
struct ParticleFloatRange {
    /** Minimum sampled value. */
    float min = 0.0f;
    /** Maximum sampled value. */
    float max = 0.0f;
};

/** Built-in volume used to generate particle spawn positions. */
enum class ParticleEmitterShape : uint32_t {
    Point = 0,
    Sphere = 1,
    Box = 2,
};

/** Capacity, emission, motion, lifetime, size, and color settings. */
struct GPUParticleSystemDesc {
    /** Maximum number of live GPU particles. */
    uint32_t max_particles = 1024;
    /** Continuously scheduled particles per second. */
    float emission_rate = 120.0f;
    /** Spawn volume type and dimensions. */
    ParticleEmitterShape emitter_shape = ParticleEmitterShape::Point;
    Vec3 emitter_position = Vec3(0.0f);
    float emitter_radius = 0.0f;
    Vec3 emitter_half_extents = Vec3(0.0f);
    /** Base initial velocity and per-axis random variance. */
    Vec3 velocity = Vec3(0.0f, 3.0f, 0.0f);
    Vec3 velocity_variance = Vec3(1.0f, 0.6f, 1.0f);
    /** Constant acceleration and velocity drag. */
    Vec3 acceleration = Vec3(0.0f, -1.5f, 0.0f);
    float drag = 0.0f;
    /** Randomized lifetime, size, rotation, and angular-velocity ranges. */
    ParticleFloatRange lifetime = {1.2f, 2.0f};
    ParticleFloatRange start_size = {0.08f, 0.16f};
    ParticleFloatRange end_size = {0.02f, 0.28f};
    ParticleFloatRange rotation = {-Pi<float>(), Pi<float>()};
    ParticleFloatRange angular_velocity = {-2.5f, 2.5f};
    /** Colors interpolated across normalized particle lifetime. */
    Vec4 start_color = Vec4(1.0f, 0.75f, 0.25f, 0.9f);
    Vec4 end_color = Vec4(0.35f, 0.45f, 1.0f, 0.0f);
    /** Enables continuous emission-rate scheduling. */
    bool emitting = true;
};

/** Compute-updated particle simulation exposed as an instance buffer. */
class GPUParticleSystem {
public:
    /** Creates a system with default settings. */
    GPUParticleSystem();
    /** Creates a system with caller-provided settings. */
    explicit GPUParticleSystem(const GPUParticleSystemDesc& desc);
    /** Releases owned GPU resources. */
    ~GPUParticleSystem();

    GPUParticleSystem(const GPUParticleSystem&) = delete;
    GPUParticleSystem& operator=(const GPUParticleSystem&) = delete;

    /** Loads the compute shader and creates state/instance buffers. */
    bool Initialize(IRenderer* renderer,
                    const std::string& update_compute_shader,
                    uint32_t frames_in_flight);
    /** Releases shaders, pipeline, and buffers. */
    void Shutdown();
    /** Returns whether GPU resources are available. */
    bool IsInitialized() const { return renderer_ != nullptr; }

    /** Replaces settings and normalizes invalid ranges. */
    void Configure(const GPUParticleSystemDesc& desc);
    /** Returns active particle settings. */
    const GPUParticleSystemDesc& GetDesc() const { return desc_; }

    void SetEmitterPosition(const Vec3& position) {
        desc_.emitter_position = position;
    }
    const Vec3& GetEmitterPosition() const {
        return desc_.emitter_position;
    }

    void SetEmitting(bool emitting) { desc_.emitting = emitting; }
    bool IsEmitting() const { return desc_.emitting; }
    void SetEmissionRate(float rate) {
        desc_.emission_rate = rate < 0.0f ? 0.0f : rate;
    }
    float GetEmissionRate() const { return desc_.emission_rate; }
    void SetAcceleration(const Vec3& acceleration) {
        desc_.acceleration = acceleration;
    }
    const Vec3& GetAcceleration() const { return desc_.acceleration; }
    void SetDrag(float drag) {
        desc_.drag = drag < 0.0f ? 0.0f : drag;
    }
    float GetDrag() const { return desc_.drag; }

    /** Sets deterministic random seed used by future spawns. */
    void SetSeed(uint32_t seed);
    /** Requests removal of all live particles. */
    void Clear();
    /** Schedules an immediate burst and returns accepted spawn count. */
    uint32_t Emit(uint32_t count);
    /** Updates and sorts particles for one frame. */
    bool Update(float delta_time,
                uint32_t frame_index,
                const Vec3& camera_position,
                const Vec3& camera_up = Vec3(0.0f, 1.0f, 0.0f));
    /** Adds the scheduled compute update to a RenderGraph. */
    bool AddRenderGraphPass(RenderGraph& graph) const;

    /** Returns per-frame instance data for particle rendering. */
    InstanceBufferHandle GetInstanceBuffer(uint32_t frame_index) const;
    /** Returns the number of instances emitted by the latest update. */
    uint32_t GetInstanceCount() const;
    uint32_t GetMaxParticles() const { return desc_.max_particles; }
    uint32_t GetLastSpawnCount() const { return last_spawn_count_; }

    /** Builds a draw call using this system's current instance buffer. */
    DrawCall CreateDrawCall(MeshHandle mesh,
                            PipelineHandle pipeline,
                            uint32_t frame_index,
                            const FrameParams& frame,
                            const MaterialParameters& material = {}) const;

private:
    void NormalizeDesc();
    bool CreateBuffers();
    void DestroyBuffers();
    void ResetScheduling();

    GPUParticleSystemDesc desc_;
    IRenderer* renderer_ = nullptr;
    std::string update_compute_shader_;
    ShaderModuleHandle update_shader_ = INVALID_SHADER_MODULE;
    PipelineHandle update_pipeline_ = INVALID_PIPELINE;
    BufferHandle particle_state_buffer_ = INVALID_BUFFER;
    std::vector<InstanceBufferHandle> instance_buffers_;
    std::vector<BufferHandle> parameter_buffers_;
    uint32_t frames_in_flight_ = 0;
    uint32_t current_frame_index_ = 0;
    uint32_t dispatch_group_count_ = 0;
    size_t particle_state_buffer_size_ = 0;
    size_t instance_buffer_size_ = 0;
    float emission_accumulator_ = 0.0f;
    float elapsed_time_ = 0.0f;
    uint32_t spawn_cursor_ = 0;
    uint32_t pending_burst_count_ = 0;
    uint32_t last_spawn_count_ = 0;
    uint32_t seed_ = 0x5EEDu;
    bool clear_requested_ = true;
};

/** Creates the unit quad mesh expected by built-in particle shaders. */
MeshData CreateParticleBillboardMeshData();

}  // namespace leisure
