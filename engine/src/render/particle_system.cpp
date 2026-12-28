#include "leisure/render/particle_system.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "leisure/core/logger.h"
#include "leisure/render/render_graph.h"

namespace leisure {
namespace {

constexpr uint32_t kParticleThreadsPerGroup = 64;

struct alignas(16) GPUParticleState {
  Vec4 position_age = Vec4(0.0f);
  Vec4 velocity_lifetime = Vec4(0.0f);
  Vec4 size_rotation = Vec4(0.0f);
  Vec4 start_color = Vec4(0.0f);
  Vec4 end_color = Vec4(0.0f);
};

static_assert(sizeof(GPUParticleState) == 80,
              "GPUParticleState must match the compute shader layout");

struct alignas(16) GPUParticleDispatchParams {
  Vec4 emitter_position_radius = Vec4(0.0f);
  Vec4 emitter_extents_shape = Vec4(0.0f);
  Vec4 velocity_emission = Vec4(0.0f);
  Vec4 velocity_variance_seed = Vec4(0.0f);
  Vec4 acceleration_drag = Vec4(0.0f);
  Vec4 lifetime_start_size = Vec4(0.0f);
  Vec4 end_size_rotation = Vec4(0.0f);
  Vec4 angular_delta_time = Vec4(0.0f);
  Vec4 start_color = Vec4(1.0f);
  Vec4 end_color = Vec4(1.0f);
  Vec4 camera_position_spawn = Vec4(0.0f);
  Vec4 camera_up_frame = Vec4(0.0f);
  Vec4 cursor_capacity = Vec4(0.0f);
};

static_assert(sizeof(GPUParticleDispatchParams) == 208,
              "GPUParticleDispatchParams must match the compute shader layout");

uint32_t AddSaturated(uint32_t lhs, uint32_t rhs, uint32_t limit) {
  if (lhs >= limit) {
    return limit;
  }
  return std::min(limit, lhs + std::min(rhs, limit - lhs));
}

float RangeMin(float value, float minimum) { return std::max(value, minimum); }

} // namespace

GPUParticleSystem::GPUParticleSystem() { Configure(desc_); }

GPUParticleSystem::GPUParticleSystem(const GPUParticleSystemDesc &desc) {
  Configure(desc);
}

GPUParticleSystem::~GPUParticleSystem() { Shutdown(); }

bool GPUParticleSystem::Initialize(IRenderer *renderer,
                                   const std::string &update_compute_shader,
                                   uint32_t frames_in_flight) {
  Shutdown();
  if (!renderer || frames_in_flight == 0) {
    return false;
  }

  renderer_ = renderer;
  update_compute_shader_ = update_compute_shader;
  frames_in_flight_ = frames_in_flight;

  update_shader_ = renderer_->LoadShaderModule(update_compute_shader_, "main");
  if (update_shader_ == INVALID_SHADER_MODULE) {
    LOG_ERROR("Failed to load GPU particle compute shader: {}",
              update_compute_shader_);
    Shutdown();
    return false;
  }

  update_pipeline_ = renderer_->CreateComputeTechnique(update_shader_);
  if (update_pipeline_ == INVALID_TECHNIQUE) {
    LOG_ERROR("Failed to create GPU particle compute pipeline");
    Shutdown();
    return false;
  }

  if (!CreateBuffers()) {
    Shutdown();
    return false;
  }

  return true;
}

void GPUParticleSystem::Shutdown() {
  DestroyBuffers();
  if (renderer_) {
    if (update_pipeline_ != INVALID_TECHNIQUE) {
      renderer_->DestroyTechnique(update_pipeline_);
    }
    if (update_shader_ != INVALID_SHADER_MODULE) {
      renderer_->DestroyShaderModule(update_shader_);
    }
  }

  renderer_ = nullptr;
  update_compute_shader_.clear();
  update_shader_ = INVALID_SHADER_MODULE;
  update_pipeline_ = INVALID_TECHNIQUE;
  frames_in_flight_ = 0;
  current_frame_index_ = 0;
}

void GPUParticleSystem::Configure(const GPUParticleSystemDesc &desc) {
  const bool recreate_buffers = renderer_ != nullptr;
  if (recreate_buffers) {
    DestroyBuffers();
  }

  desc_ = desc;
  NormalizeDesc();
  ResetScheduling();

  if (recreate_buffers && !CreateBuffers()) {
    LOG_ERROR("Failed to recreate GPU particle buffers");
    Shutdown();
  }
}

void GPUParticleSystem::SetSeed(uint32_t seed) {
  seed_ = seed == 0 ? 1u : seed;
}

void GPUParticleSystem::Clear() {
  ResetScheduling();
  clear_requested_ = true;
}

uint32_t GPUParticleSystem::Emit(uint32_t count) {
  const uint32_t previous_count = pending_burst_count_;
  pending_burst_count_ =
      AddSaturated(pending_burst_count_, count, desc_.max_particles);
  return pending_burst_count_ - previous_count;
}

bool GPUParticleSystem::Update(float delta_time, uint32_t frame_index,
                               const Vec3 &camera_position,
                               const Vec3 &camera_up) {
  if (!renderer_ || parameter_buffers_.empty()) {
    return false;
  }

  current_frame_index_ = frame_index % frames_in_flight_;
  const float safe_delta_time = std::max(0.0f, delta_time);
  elapsed_time_ += safe_delta_time;

  uint32_t spawn_count = pending_burst_count_;
  pending_burst_count_ = 0;
  if (desc_.emitting && desc_.emission_rate > 0.0f && safe_delta_time > 0.0f) {
    emission_accumulator_ += desc_.emission_rate * safe_delta_time;
    const auto continuous_spawn =
        static_cast<uint32_t>(std::floor(emission_accumulator_));
    if (continuous_spawn > 0) {
      emission_accumulator_ -= static_cast<float>(continuous_spawn);
      spawn_count =
          AddSaturated(spawn_count, continuous_spawn, desc_.max_particles);
    }
  }
  spawn_count = std::min(spawn_count, desc_.max_particles);
  last_spawn_count_ = spawn_count;

  GPUParticleDispatchParams params;
  params.emitter_position_radius =
      Vec4(desc_.emitter_position, desc_.emitter_radius);
  params.emitter_extents_shape =
      Vec4(desc_.emitter_half_extents,
           static_cast<float>(static_cast<uint32_t>(desc_.emitter_shape)));
  params.velocity_emission = Vec4(desc_.velocity, desc_.emission_rate);
  params.velocity_variance_seed =
      Vec4(desc_.velocity_variance, static_cast<float>(seed_));
  params.acceleration_drag = Vec4(desc_.acceleration, desc_.drag);
  params.lifetime_start_size = Vec4(desc_.lifetime.min, desc_.lifetime.max,
                                    desc_.start_size.min, desc_.start_size.max);
  params.end_size_rotation = Vec4(desc_.end_size.min, desc_.end_size.max,
                                  desc_.rotation.min, desc_.rotation.max);
  params.angular_delta_time =
      Vec4(desc_.angular_velocity.min, desc_.angular_velocity.max,
           safe_delta_time, elapsed_time_);
  params.start_color = desc_.start_color;
  params.end_color = desc_.end_color;
  params.camera_position_spawn =
      Vec4(camera_position, static_cast<float>(spawn_count));
  params.camera_up_frame =
      Vec4(camera_up, static_cast<float>(current_frame_index_));
  params.cursor_capacity = Vec4(static_cast<float>(spawn_cursor_),
                                static_cast<float>(desc_.max_particles),
                                clear_requested_ ? 1.0f : 0.0f, 0.0f);

  const BufferHandle params_buffer = parameter_buffers_[current_frame_index_];
  if (!renderer_->UpdateBuffer(params_buffer, &params,
                               sizeof(GPUParticleDispatchParams))) {
    return false;
  }

  if (spawn_count > 0) {
    spawn_cursor_ = (spawn_cursor_ + spawn_count) % desc_.max_particles;
  }
  clear_requested_ = false;
  return true;
}

bool GPUParticleSystem::AddRenderGraphPass(RenderGraph &graph) const {
  if (!renderer_ || update_pipeline_ == INVALID_TECHNIQUE ||
      particle_state_buffer_ == INVALID_BUFFER ||
      current_frame_index_ >= instance_buffers_.size() ||
      current_frame_index_ >= parameter_buffers_.size()) {
    return false;
  }

  const BufferHandle particle_state_buffer = particle_state_buffer_;
  const InstanceBufferHandle instance_buffer =
      instance_buffers_[current_frame_index_];
  const BufferHandle params_buffer = parameter_buffers_[current_frame_index_];
  const size_t state_size = particle_state_buffer_size_;
  const size_t instance_size = instance_buffer_size_;
  const uint32_t group_count = dispatch_group_count_;
  const TechniqueHandle pipeline = update_pipeline_;
  IRenderer *renderer = renderer_;

  graph.AddPass(
      "GPU Particles Update",
      [particle_state_buffer, instance_buffer, params_buffer, state_size,
       instance_size](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadStorageBuffer(
            params_buffer,
            {.offset = 0, .size = sizeof(GPUParticleDispatchParams)});
        builder.WriteStorageBuffer(particle_state_buffer,
                                   {.offset = 0, .size = state_size});
        builder.WriteStorageBuffer(instance_buffer,
                                   {.offset = 0, .size = instance_size});
      },
      [renderer, pipeline, particle_state_buffer, instance_buffer,
       params_buffer, state_size, instance_size,
       group_count](const RenderGraphContext &context) {
        PassParameters parameters;
        parameters.SetBuffer(leisure::ParameterId::Literal("gParticleStates"),
                             particle_state_buffer, 0, state_size);
        parameters.SetBuffer(leisure::ParameterId::Literal("gInstanceData"),
                             instance_buffer, 0, instance_size);
        parameters.SetBuffer(leisure::ParameterId::Literal("gParticleParams"),
                             params_buffer, 0,
                             sizeof(GPUParticleDispatchParams));
        return renderer->DispatchCompute(context.command_buffer, pipeline,
                                         group_count, 1, 1, parameters);
      });
  return true;
}

InstanceBufferHandle
GPUParticleSystem::GetInstanceBuffer(uint32_t frame_index) const {
  if (instance_buffers_.empty()) {
    return INVALID_INSTANCE_BUFFER;
  }
  return instance_buffers_[frame_index % instance_buffers_.size()];
}

uint32_t GPUParticleSystem::GetInstanceCount() const {
  return renderer_ ? desc_.max_particles : 0;
}

void GPUParticleSystem::NormalizeDesc() {
  desc_.max_particles = std::max(1u, desc_.max_particles);
  desc_.emission_rate = std::max(0.0f, desc_.emission_rate);
  desc_.emitter_radius = std::max(0.0f, desc_.emitter_radius);
  desc_.emitter_half_extents = Max(desc_.emitter_half_extents, Vec3(0.0f));
  desc_.lifetime.min = RangeMin(desc_.lifetime.min, 0.001f);
  desc_.lifetime.max = std::max(desc_.lifetime.min, desc_.lifetime.max);
  desc_.start_size.min = std::max(0.0f, desc_.start_size.min);
  desc_.start_size.max = std::max(desc_.start_size.min, desc_.start_size.max);
  desc_.end_size.min = std::max(0.0f, desc_.end_size.min);
  desc_.end_size.max = std::max(desc_.end_size.min, desc_.end_size.max);
  desc_.drag = std::max(0.0f, desc_.drag);
}

bool GPUParticleSystem::CreateParticleStateBuffer() {
  std::vector<GPUParticleState> initial_states(desc_.max_particles);
  particle_state_buffer_ = renderer_->CreateBuffer({
      .size = particle_state_buffer_size_,
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(GPUParticleState),
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = initial_states.data(),
      .debug_name = "Particle state buffer",
  });
  if (particle_state_buffer_ == INVALID_BUFFER) {
    return false;
  }
  return true;
}

bool GPUParticleSystem::CreateParticleInstanceBuffers() {
  std::vector<InstanceData> initial_instances(desc_.max_particles);
  for (InstanceData &instance : initial_instances) {
    instance.transform = Mat4(0.0f);
    instance.color = Vec4(0.0f);
  }

  instance_buffers_.assign(frames_in_flight_, INVALID_INSTANCE_BUFFER);
  for (InstanceBufferHandle &buffer : instance_buffers_) {
    // These instance buffers are compute outputs, not CPU-streamed instance
    // inputs. D3D12 upload-heap buffers cannot be UAV resources, so keep the
    // particle output device-local on every backend.
    buffer = renderer_->CreateBuffer({
        .size = instance_buffer_size_,
        .usage = RHIBufferUsage::Storage,
        .structure_stride = sizeof(InstanceData),
        .memory_class = RHIMemoryClass::GpuOnly,
        .initial_data = initial_instances.data(),
        .debug_name = "Particle instance output buffer",
    });
    if (buffer == INVALID_INSTANCE_BUFFER) {
      DestroyBuffers();
      return false;
    }
  }
  return true;
}

bool GPUParticleSystem::CreateParticleParameterBuffers() {
  GPUParticleDispatchParams initial_params;
  parameter_buffers_.assign(frames_in_flight_, INVALID_BUFFER);
  for (BufferHandle &buffer : parameter_buffers_) {
    buffer = renderer_->CreateBuffer({
        .size = sizeof(GPUParticleDispatchParams),
        .usage = RHIBufferUsage::Uniform,
        .memory_class = RHIMemoryClass::CpuToGpu,
        .initial_data = &initial_params,
        .debug_name = "Particle dispatch parameters",
    });
    if (buffer == INVALID_BUFFER) {
      DestroyBuffers();
      return false;
    }
  }
  return true;
}

bool GPUParticleSystem::CreateBuffers() {
  if (!renderer_ || frames_in_flight_ == 0 || desc_.max_particles == 0) {
    return false;
  }

  particle_state_buffer_size_ = sizeof(GPUParticleState) * desc_.max_particles;
  instance_buffer_size_ = sizeof(InstanceData) * desc_.max_particles;
  dispatch_group_count_ = (desc_.max_particles + kParticleThreadsPerGroup - 1) /
                          kParticleThreadsPerGroup;

  if (!CreateParticleStateBuffer() || !CreateParticleInstanceBuffers() ||
      !CreateParticleParameterBuffers()) {
    return false;
  }
  clear_requested_ = true;
  return true;
}

void GPUParticleSystem::DestroyBuffers() {
  if (renderer_) {
    if (particle_state_buffer_ != INVALID_BUFFER) {
      renderer_->DestroyBuffer(particle_state_buffer_);
    }
    for (InstanceBufferHandle buffer : instance_buffers_) {
      renderer_->DestroyBuffer(buffer);
    }
    for (BufferHandle buffer : parameter_buffers_) {
      if (buffer != INVALID_BUFFER) {
        renderer_->DestroyBuffer(buffer);
      }
    }
  }

  particle_state_buffer_ = INVALID_BUFFER;
  instance_buffers_.clear();
  parameter_buffers_.clear();
  dispatch_group_count_ = 0;
  particle_state_buffer_size_ = 0;
  instance_buffer_size_ = 0;
}

void GPUParticleSystem::ResetScheduling() {
  emission_accumulator_ = 0.0f;
  elapsed_time_ = 0.0f;
  spawn_cursor_ = 0;
  pending_burst_count_ = 0;
  last_spawn_count_ = 0;
  clear_requested_ = true;
}

MeshData CreateParticleBillboardMeshData() {
  MeshData mesh;
  mesh.vertices.resize(4);

  mesh.vertices[0].position = Vec3(-0.5f, -0.5f, 0.0f);
  mesh.vertices[0].texcoord = Vec2(0.0f, 1.0f);
  mesh.vertices[1].position = Vec3(0.5f, -0.5f, 0.0f);
  mesh.vertices[1].texcoord = Vec2(1.0f, 1.0f);
  mesh.vertices[2].position = Vec3(0.5f, 0.5f, 0.0f);
  mesh.vertices[2].texcoord = Vec2(1.0f, 0.0f);
  mesh.vertices[3].position = Vec3(-0.5f, 0.5f, 0.0f);
  mesh.vertices[3].texcoord = Vec2(0.0f, 0.0f);

  for (Vertex &vertex : mesh.vertices) {
    vertex.color = Vec3(1.0f);
    vertex.normal = Vec3(0.0f, 0.0f, 1.0f);
    vertex.tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);
  }

  mesh.indices = {0, 1, 2, 2, 3, 0};
  MeshSubmeshRange range;
  range.first_index = 0;
  range.index_count = static_cast<uint32_t>(mesh.indices.size());
  range.first_vertex = 0;
  range.vertex_count = static_cast<uint32_t>(mesh.vertices.size());
  mesh.submeshes.push_back(range);
  return mesh;
}

} // namespace leisure
