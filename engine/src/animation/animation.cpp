#include "leisure/animation/animation.h"

#include <limits>

#include <leisure/core/logger.h>
#include <leisure/math/math.h>

#include "leisure/core/resource_manager.h"
#include "leisure/render/material.h"
#include "leisure/render/renderer.h"

namespace leisure {
namespace {

constexpr uint32_t kInvalidAnimation = std::numeric_limits<uint32_t>::max();

Vec4 CubicHermite(const Vec4 &value0, const Vec4 &out_tangent,
                  const Vec4 &value1, const Vec4 &in_tangent, float alpha,
                  float interval) {
  const float alpha2 = alpha * alpha;
  const float alpha3 = alpha2 * alpha;
  return (2.0f * alpha3 - 3.0f * alpha2 + 1.0f) * value0 +
         (alpha3 - 2.0f * alpha2 + alpha) * interval * out_tangent +
         (-2.0f * alpha3 + 3.0f * alpha2) * value1 +
         (alpha3 - alpha2) * interval * in_tangent;
}

} // namespace

void PropertyAnimator::Clear() {
  tracks_.clear();
  time_ = 0.0f;
  duration_ = 0.0f;
  playing_ = false;
}

void PropertyAnimator::Play() { playing_ = true; }

void PropertyAnimator::Pause() { playing_ = false; }

void PropertyAnimator::Stop() {
  playing_ = false;
  time_ = 0.0f;
  Apply();
}

void PropertyAnimator::Update(float delta_time) {
  if (!playing_ || tracks_.empty()) {
    return;
  }
  if (duration_ <= 0.0f) {
    Apply();
    playing_ = false;
    return;
  }

  time_ += delta_time * speed_;
  if (looping_) {
    time_ = std::fmod(time_, duration_);
    if (time_ < 0.0f) {
      time_ += duration_;
    }
  } else {
    if (time_ >= duration_) {
      time_ = duration_;
      playing_ = false;
    } else if (time_ <= 0.0f) {
      time_ = 0.0f;
      playing_ = false;
    }
  }
  Apply();
}

void PropertyAnimator::Seek(float time) {
  time_ = std::clamp(time, 0.0f, duration_);
  Apply();
}

void PropertyAnimator::Apply() {
  for (const auto &track : tracks_) {
    track->Apply(time_);
  }
}

Mat4 ModelNodeTransform::ToMatrix() const {
  if (uses_matrix) {
    return matrix;
  }
  return Translate(Mat4(1.0f), translation) * Mat4Cast(rotation) *
         Scale(Mat4(1.0f), scale);
}

SkeletalAnimator::SkeletalAnimator(const ModelResource *model) : model_(model) {
  ResetPose();
  if (!model_ || model_->GetAnimations().empty()) {
    animation_index_ = kInvalidAnimation;
    playing_ = false;
  }
}

bool SkeletalAnimator::SetAnimation(uint32_t animation_index) {
  if (!model_ || animation_index >= model_->GetAnimations().size()) {
    return false;
  }
  animation_index_ = animation_index;
  playback_start_time_ = 0.0f;
  playback_end_time_ = -1.0f;
  time_ = 0.0f;
  EvaluatePose();
  return true;
}

bool SkeletalAnimator::SetAnimation(const std::string &animation_name) {
  if (!model_) {
    return false;
  }
  const auto &animations = model_->GetAnimations();
  for (uint32_t i = 0; i < animations.size(); ++i) {
    if (animations[i].name == animation_name) {
      return SetAnimation(i);
    }
  }
  return false;
}

bool SkeletalAnimator::SetPlaybackRange(float start_time, float end_time) {
  const float duration = GetDuration();
  if (!std::isfinite(start_time) || !std::isfinite(end_time) ||
      start_time < 0.0f || end_time <= start_time ||
      end_time > duration + 1e-4f) {
    return false;
  }
  playback_start_time_ = std::clamp(start_time, 0.0f, duration);
  playback_end_time_ =
      std::clamp(end_time, playback_start_time_, duration);
  time_ = std::clamp(time_, playback_start_time_, playback_end_time_);
  EvaluatePose();
  return true;
}

void SkeletalAnimator::ClearPlaybackRange() {
  playback_start_time_ = 0.0f;
  playback_end_time_ = -1.0f;
  time_ = std::clamp(time_, 0.0f, GetDuration());
  EvaluatePose();
}

void SkeletalAnimator::SetLoopBlendDuration(float duration) {
  loop_blend_duration_ = std::isfinite(duration) && duration > 0.0f
                             ? duration
                             : 0.0f;
  EvaluatePose();
}

void SkeletalAnimator::Seek(float time) {
  const float end = playback_end_time_ > playback_start_time_
                        ? playback_end_time_ : GetDuration();
  time_ = std::clamp(time, playback_start_time_, end);
  EvaluatePose();
}

void SkeletalAnimator::Update(float delta_time) {
  if (!model_) {
    return;
  }
  const float duration = GetDuration();
  const float range_end = playback_end_time_ > playback_start_time_
                              ? playback_end_time_ : duration;
  const float range_duration = range_end - playback_start_time_;
  if (playing_ && range_duration > 0.0f) {
    time_ += delta_time * speed_;
    if (looping_) {
      time_ = playback_start_time_ +
              std::fmod(time_ - playback_start_time_, range_duration);
      if (time_ < playback_start_time_) {
        time_ += range_duration;
      }
    } else {
      if (time_ >= range_end) {
        time_ = range_end;
        playing_ = false;
      } else if (time_ <= playback_start_time_) {
        time_ = playback_start_time_;
        playing_ = false;
      }
    }
  }
  EvaluatePose();
}

void SkeletalAnimator::ResetPose() {
  local_pose_.clear();
  node_world_transforms_.clear();
  time_ = playback_start_time_;
  if (!model_) {
    return;
  }
  const auto &nodes = model_->GetNodes();
  if (node_scale_multipliers_.size() != nodes.size()) {
    node_scale_multipliers_.assign(nodes.size(), Vec3(1.0f));
  }
  if (node_translation_amplitudes_.size() != nodes.size()) {
    node_translation_amplitudes_.assign(nodes.size(), 1.0f);
  }
  if (node_rotation_amplitudes_.size() != nodes.size()) {
    node_rotation_amplitudes_.assign(nodes.size(), 1.0f);
  }
  local_pose_.reserve(nodes.size());
  for (const auto &node : nodes) {
    local_pose_.push_back(node.transform);
  }
  node_world_transforms_.resize(nodes.size(), Mat4(1.0f));
  UpdateWorldTransforms();
}

bool SkeletalAnimator::SetNodeScaleMultiplier(uint32_t node_index,
                                               const Vec3 &multiplier) {
  if (!model_ || node_index >= model_->GetNodes().size() ||
      model_->GetNodes()[node_index].transform.uses_matrix) {
    return false;
  }
  if (node_scale_multipliers_.size() != model_->GetNodes().size()) {
    node_scale_multipliers_.assign(model_->GetNodes().size(), Vec3(1.0f));
  }
  node_scale_multipliers_[node_index] = Clamp(
      multiplier, Vec3(0.25f), Vec3(4.0f));
  EvaluatePose();
  return true;
}

bool SkeletalAnimator::SetNodeTranslationAmplitude(uint32_t node_index,
                                                   float amplitude) {
  if (!model_ || node_index >= model_->GetNodes().size() ||
      model_->GetNodes()[node_index].transform.uses_matrix) {
    return false;
  }
  if (node_translation_amplitudes_.size() != model_->GetNodes().size()) {
    node_translation_amplitudes_.assign(model_->GetNodes().size(), 1.0f);
  }
  node_translation_amplitudes_[node_index] =
      std::clamp(amplitude, 0.0f, 3.0f);
  EvaluatePose();
  return true;
}

bool SkeletalAnimator::SetNodeRotationAmplitude(uint32_t node_index,
                                                 float amplitude) {
  if (!model_ || node_index >= model_->GetNodes().size() ||
      model_->GetNodes()[node_index].transform.uses_matrix) {
    return false;
  }
  if (node_rotation_amplitudes_.size() != model_->GetNodes().size()) {
    node_rotation_amplitudes_.assign(model_->GetNodes().size(), 1.0f);
  }
  node_rotation_amplitudes_[node_index] = std::clamp(amplitude, 0.0f, 3.0f);
  EvaluatePose();
  return true;
}

void SkeletalAnimator::ClearNodePoseModifiers() {
  if (!model_) {
    node_scale_multipliers_.clear();
    node_translation_amplitudes_.clear();
    node_rotation_amplitudes_.clear();
    return;
  }
  node_scale_multipliers_.assign(model_->GetNodes().size(), Vec3(1.0f));
  node_translation_amplitudes_.assign(model_->GetNodes().size(), 1.0f);
  node_rotation_amplitudes_.assign(model_->GetNodes().size(), 1.0f);
  EvaluatePose();
}

float SkeletalAnimator::GetDuration() const {
  if (!model_ || animation_index_ >= model_->GetAnimations().size()) {
    return 0.0f;
  }
  return model_->GetAnimations()[animation_index_].duration;
}

Mat4 SkeletalAnimator::GetNodeWorldTransform(uint32_t node_index) const {
  if (node_index >= node_world_transforms_.size()) {
    return Mat4(1.0f);
  }
  return node_world_transforms_[node_index];
}

bool SkeletalAnimator::BuildSkinMatrices(uint32_t skin_index,
                                         uint32_t mesh_node_index,
                                         std::vector<Mat4> *matrices) const {
  if (!matrices || !model_ || skin_index >= model_->GetSkins().size()) {
    return false;
  }

  const auto &skin = model_->GetSkins()[skin_index];
  matrices->resize(skin.joints.size(), Mat4(1.0f));
  const Mat4 inverse_mesh_transform =
      Inverse(GetNodeWorldTransform(mesh_node_index));
  for (size_t i = 0; i < skin.joints.size(); ++i) {
    const uint32_t joint_node = skin.joints[i];
    if (joint_node >= node_world_transforms_.size()) {
      continue;
    }
    const Mat4 inverse_bind = i < skin.inverse_bind_matrices.size()
                                  ? skin.inverse_bind_matrices[i]
                                  : Mat4(1.0f);
    (*matrices)[i] = inverse_mesh_transform *
                     node_world_transforms_[joint_node] * inverse_bind;
  }
  return true;
}

void SkeletalAnimator::ApplyAnimationClip(
    const ModelAnimationClip &clip) {
  const float range_end = playback_end_time_ > playback_start_time_
                              ? playback_end_time_
                              : clip.duration;
  const float range_duration = range_end - playback_start_time_;
  const float blend_duration =
      std::min(loop_blend_duration_, range_duration * 0.5f);
  float blend_alpha = 0.0f;
  float blend_target_time = playback_start_time_;
  bool blend_loop_boundary = false;
  if (looping_ && blend_duration > 0.0f && speed_ > 0.0f &&
      time_ >= range_end - blend_duration) {
    const float linear_alpha =
        std::clamp((time_ - (range_end - blend_duration)) /
                       blend_duration,
                   0.0f, 1.0f);
    blend_alpha =
        linear_alpha * linear_alpha * (3.0f - 2.0f * linear_alpha);
    blend_loop_boundary = true;
  } else if (looping_ && blend_duration > 0.0f && speed_ < 0.0f &&
             time_ <= playback_start_time_ + blend_duration) {
    const float linear_alpha =
        std::clamp((playback_start_time_ + blend_duration - time_) /
                       blend_duration,
                   0.0f, 1.0f);
    blend_alpha =
        linear_alpha * linear_alpha * (3.0f - 2.0f * linear_alpha);
    blend_target_time = range_end;
    blend_loop_boundary = true;
  }
  for (const auto &channel : clip.channels) {
    if (channel.node_index >= local_pose_.size() || channel.times.empty() ||
        channel.values.empty()) {
      continue;
    }
    auto &transform = local_pose_[channel.node_index];
    transform.uses_matrix = false;
    Vec4 value = SampleChannel(channel, time_);
    if (blend_loop_boundary) {
      const Vec4 target = SampleChannel(channel, blend_target_time);
      if (channel.path == ModelAnimationPath::Rotation) {
        const Quat rotation(value.w, value.x, value.y, value.z);
        const Quat target_rotation(target.w, target.x, target.y, target.z);
        const Quat blended =
            Normalize(Slerp(rotation, target_rotation, blend_alpha));
        value = Vec4(blended.x, blended.y, blended.z, blended.w);
      } else {
        value = Mix(value, target, blend_alpha);
      }
    }
    switch (channel.path) {
    case ModelAnimationPath::Translation:
      transform.translation = Vec3(value);
      break;
    case ModelAnimationPath::Rotation:
      transform.rotation =
          Normalize(Quat(value.w, value.x, value.y, value.z));
      break;
    case ModelAnimationPath::Scale:
      transform.scale = Vec3(value);
      break;
    }
  }
}

void SkeletalAnimator::ApplyNodePoseModifiers() {
  const auto &nodes = model_->GetNodes();
  for (size_t i = 0; i < local_pose_.size(); ++i) {
    auto &transform = local_pose_[i];
    const bool modifies_translation =
        i < node_translation_amplitudes_.size() &&
        std::abs(node_translation_amplitudes_[i] - 1.0f) > 1e-6f;
    const bool modifies_rotation =
        i < node_rotation_amplitudes_.size() &&
        std::abs(node_rotation_amplitudes_[i] - 1.0f) > 1e-6f;
    const bool modifies_scale =
        i < node_scale_multipliers_.size() &&
        (std::abs(node_scale_multipliers_[i].x - 1.0f) > 1e-6f ||
         std::abs(node_scale_multipliers_[i].y - 1.0f) > 1e-6f ||
         std::abs(node_scale_multipliers_[i].z - 1.0f) > 1e-6f);
    if (!modifies_translation && !modifies_rotation && !modifies_scale) {
      continue;
    }
    // Explicit matrix nodes cannot be safely modified without a full affine
    // decomposition. Public setters reject them, preserving their authored
    // transform instead of silently replacing it with identity TRS fields.
    transform.uses_matrix = false;
    if (modifies_translation) {
      const float amplitude = node_translation_amplitudes_[i];
      transform.translation = Mix(nodes[i].transform.translation,
                                  transform.translation, amplitude);
    }
    if (modifies_rotation) {
      const float amplitude = node_rotation_amplitudes_[i];
      transform.rotation = Normalize(Slerp(
          nodes[i].transform.rotation, transform.rotation, amplitude));
    }
    if (modifies_scale) {
      transform.scale *= node_scale_multipliers_[i];
    }
  }
}

void SkeletalAnimator::EvaluatePose() {
  if (!model_) {
    return;
  }

  const auto &nodes = model_->GetNodes();
  if (local_pose_.size() != nodes.size()) {
    ResetPose();
  }
  for (size_t i = 0; i < nodes.size(); ++i) {
    local_pose_[i] = nodes[i].transform;
  }

  if (animation_index_ < model_->GetAnimations().size()) {
    ApplyAnimationClip(model_->GetAnimations()[animation_index_]);
  }
  ApplyNodePoseModifiers();
  UpdateWorldTransforms();
}

void SkeletalAnimator::UpdateWorldTransforms() {
  if (!model_) {
    return;
  }
  const auto &nodes = model_->GetNodes();
  node_world_transforms_.resize(nodes.size(), Mat4(1.0f));

  std::function<void(uint32_t, const Mat4 &)> update_node;
  update_node = [&](uint32_t node_index, const Mat4 &parent_transform) {
    if (node_index >= nodes.size() || node_index >= local_pose_.size()) {
      return;
    }
    node_world_transforms_[node_index] =
        parent_transform * local_pose_[node_index].ToMatrix();
    for (uint32_t child : nodes[node_index].children) {
      update_node(child, node_world_transforms_[node_index]);
    }
  };

  const auto &roots = model_->GetSceneRootNodes();
  if (!roots.empty()) {
    for (uint32_t root : roots) {
      update_node(root, Mat4(1.0f));
    }
  } else {
    for (uint32_t i = 0; i < nodes.size(); ++i) {
      if (nodes[i].parent_index < 0) {
        update_node(i, Mat4(1.0f));
      }
    }
  }
}

Vec4 SkeletalAnimator::SampleChannel(const ModelAnimationChannel &channel,
                                     float time) const {
  if (time <= channel.times.front()) {
    return channel.values.front();
  }
  if (time >= channel.times.back()) {
    return channel.values.back();
  }

  auto upper =
      std::upper_bound(channel.times.begin(), channel.times.end(), time);
  const size_t next_index = static_cast<size_t>(upper - channel.times.begin());
  const size_t previous_index = next_index - 1;
  if (channel.interpolation == AnimationInterpolation::Step) {
    return channel.values[previous_index];
  }

  const float interval =
      channel.times[next_index] - channel.times[previous_index];
  const float alpha = interval > 0.0f
                          ? (time - channel.times[previous_index]) / interval
                          : 0.0f;
  if (channel.interpolation == AnimationInterpolation::CubicSpline &&
      previous_index < channel.out_tangents.size() &&
      next_index < channel.in_tangents.size()) {
    Vec4 value = CubicHermite(channel.values[previous_index],
                              channel.out_tangents[previous_index],
                              channel.values[next_index],
                              channel.in_tangents[next_index], alpha, interval);
    if (channel.path == ModelAnimationPath::Rotation) {
      const Quat rotation = Normalize(Quat(value.w, value.x, value.y, value.z));
      return Vec4(rotation.x, rotation.y, rotation.z, rotation.w);
    }
    return value;
  }

  if (channel.path == ModelAnimationPath::Rotation) {
    const Quat previous(
        channel.values[previous_index].w, channel.values[previous_index].x,
        channel.values[previous_index].y, channel.values[previous_index].z);
    const Quat next(channel.values[next_index].w, channel.values[next_index].x,
                    channel.values[next_index].y, channel.values[next_index].z);
    const Quat rotation = Normalize(Slerp(previous, next, alpha));
    return Vec4(rotation.x, rotation.y, rotation.z, rotation.w);
  }
  return Mix(channel.values[previous_index], channel.values[next_index], alpha);
}

GPUSkinningPalette::~GPUSkinningPalette() { Cleanup(); }

bool GPUSkinningPalette::Initialize(IRenderer *renderer, uint32_t frame_count,
                                    uint32_t max_joint_count) {
  Cleanup();
  if (!renderer || frame_count == 0 || max_joint_count == 0) {
    return false;
  }

  renderer_ = renderer;
  max_joint_count_ = max_joint_count;
  std::vector<Mat4> identity_matrices(max_joint_count_, Mat4(1.0f));
  buffers_.reserve(frame_count);
  for (uint32_t i = 0; i < frame_count; ++i) {
    BufferHandle buffer = renderer_->CreateBuffer({
        .size = sizeof(Mat4) * max_joint_count_,
        .usage = RHIBufferUsage::Storage,
        .structure_stride = sizeof(Mat4),
        .memory_class = RHIMemoryClass::CpuToGpu,
        .initial_data = identity_matrices.data(),
        .debug_name = "Skinning palette buffer",
    });
    if (buffer == INVALID_BUFFER) {
      Cleanup();
      return false;
    }
    buffers_.push_back(buffer);
  }
  return true;
}

void GPUSkinningPalette::Cleanup() {
  if (renderer_) {
    for (BufferHandle buffer : buffers_) {
      renderer_->RetireBuffer(buffer);
    }
  }
  buffers_.clear();
  renderer_ = nullptr;
  max_joint_count_ = 0;
}

bool GPUSkinningPalette::Update(uint32_t frame_index,
                                std::span<const Mat4> joint_matrices) {
  if (!renderer_ || frame_index >= buffers_.size() ||
      joint_matrices.size() > max_joint_count_) {
    return false;
  }
  if (joint_matrices.empty()) {
    return true;
  }
  return renderer_->UpdateBuffer(buffers_[frame_index], joint_matrices.data(),
                                 joint_matrices.size_bytes());
}

void GPUSkinningPalette::Bind(MaterialParameters *material,
                              uint32_t frame_index) const {
  if (!material || frame_index >= buffers_.size()) {
    return;
  }
  material->SetBuffer(leisure::ParameterId::Literal("gJointMatrices"),
                      buffers_[frame_index], 0,
                      sizeof(Mat4) * max_joint_count_);
}

} // namespace leisure
