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

struct ParticleFloatRange {
    float min = 0.0f;
    float max = 0.0f;
};

enum class ParticleEmitterShape : uint32_t {
    Point = 0,
    Sphere = 1,
    Box = 2,
};

struct GPUParticleSystemDesc {
    uint32_t max_particles = 1024;
    float emission_rate = 120.0f;
    ParticleEmitterShape emitter_shape = ParticleEmitterShape::Point;
    Vec3 emitter_position = Vec3(0.0f);
    float emitter_radius = 0.0f;
    Vec3 emitter_half_extents = Vec3(0.0f);
    Vec3 velocity = Vec3(0.0f, 3.0f, 0.0f);
    Vec3 velocity_variance = Vec3(1.0f, 0.6f, 1.0f);
    Vec3 acceleration = Vec3(0.0f, -1.5f, 0.0f);
    float drag = 0.0f;
    ParticleFloatRange lifetime = {1.2f, 2.0f};
    ParticleFloatRange start_size = {0.08f, 0.16f};
    ParticleFloatRange end_size = {0.02f, 0.28f};
    ParticleFloatRange rotation = {-Pi<float>(), Pi<float>()};
    ParticleFloatRange angular_velocity = {-2.5f, 2.5f};
    Vec4 start_color = Vec4(1.0f, 0.75f, 0.25f, 0.9f);
    Vec4 end_color = Vec4(0.35f, 0.45f, 1.0f, 0.0f);
    bool emitting = true;
};

class GPUParticleSystem {
public:
    GPUParticleSystem();
    explicit GPUParticleSystem(const GPUParticleSystemDesc& desc);
    ~GPUParticleSystem();

    GPUParticleSystem(const GPUParticleSystem&) = delete;
    GPUParticleSystem& operator=(const GPUParticleSystem&) = delete;

    bool Initialize(IRenderer* renderer,
                    const std::string& update_compute_shader,
                    uint32_t frames_in_flight);
    void Shutdown();
    bool IsInitialized() const { return renderer_ != nullptr; }

    void Configure(const GPUParticleSystemDesc& desc);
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

    void SetSeed(uint32_t seed);
    void Clear();
    uint32_t Emit(uint32_t count);
    bool Update(float delta_time,
                uint32_t frame_index,
                const Vec3& camera_position,
                const Vec3& camera_up = Vec3(0.0f, 1.0f, 0.0f));
    bool AddRenderGraphPass(RenderGraph& graph) const;

    InstanceBufferHandle GetInstanceBuffer(uint32_t frame_index) const;
    uint32_t GetInstanceCount() const;
    uint32_t GetMaxParticles() const { return desc_.max_particles; }
    uint32_t GetLastSpawnCount() const { return last_spawn_count_; }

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
    ShaderHandle update_shader_ = INVALID_SHADER;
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

MeshData CreateParticleBillboardMeshData();

}  // namespace leisure
