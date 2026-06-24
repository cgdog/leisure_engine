#include "leisure/animation/animation.h"

#include <limits>

#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

#include "leisure/core/resource_manager.h"
#include "leisure/render/material.h"
#include "leisure/render/renderer.h"

namespace leisure {
namespace {

constexpr uint32_t kInvalidAnimation = std::numeric_limits<uint32_t>::max();

glm::vec4 CubicHermite(const glm::vec4& value0,
                       const glm::vec4& out_tangent,
                       const glm::vec4& value1,
                       const glm::vec4& in_tangent, float alpha,
                       float interval) {
    const float alpha2 = alpha * alpha;
    const float alpha3 = alpha2 * alpha;
    return (2.0f * alpha3 - 3.0f * alpha2 + 1.0f) * value0 +
           (alpha3 - 2.0f * alpha2 + alpha) * interval * out_tangent +
           (-2.0f * alpha3 + 3.0f * alpha2) * value1 +
           (alpha3 - alpha2) * interval * in_tangent;
}

}  // namespace

void PropertyAnimator::Clear() {
    tracks_.clear();
    time_ = 0.0f;
    duration_ = 0.0f;
    playing_ = false;
}

void PropertyAnimator::Play() {
    playing_ = true;
}

void PropertyAnimator::Pause() {
    playing_ = false;
}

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
    for (const auto& track : tracks_) {
        track->Apply(time_);
    }
}

glm::mat4 GLTFNodeTransform::ToMatrix() const {
    if (uses_matrix) {
        return matrix;
    }
    return glm::translate(glm::mat4(1.0f), translation) *
           glm::mat4_cast(rotation) *
           glm::scale(glm::mat4(1.0f), scale);
}

SkeletalAnimator::SkeletalAnimator(std::shared_ptr<const GLTFModel> model)
    : model_(std::move(model)) {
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
    time_ = 0.0f;
    EvaluatePose();
    return true;
}

bool SkeletalAnimator::SetAnimation(const std::string& animation_name) {
    if (!model_) {
        return false;
    }
    const auto& animations = model_->GetAnimations();
    for (uint32_t i = 0; i < animations.size(); ++i) {
        if (animations[i].name == animation_name) {
            return SetAnimation(i);
        }
    }
    return false;
}

void SkeletalAnimator::Seek(float time) {
    time_ = std::clamp(time, 0.0f, GetDuration());
    EvaluatePose();
}

void SkeletalAnimator::Update(float delta_time) {
    if (!model_) {
        return;
    }
    const float duration = GetDuration();
    if (playing_ && duration > 0.0f) {
        time_ += delta_time * speed_;
        if (looping_) {
            time_ = std::fmod(time_, duration);
            if (time_ < 0.0f) {
                time_ += duration;
            }
        } else {
            if (time_ >= duration) {
                time_ = duration;
                playing_ = false;
            } else if (time_ <= 0.0f) {
                time_ = 0.0f;
                playing_ = false;
            }
        }
    }
    EvaluatePose();
}

void SkeletalAnimator::ResetPose() {
    local_pose_.clear();
    node_world_transforms_.clear();
    time_ = 0.0f;
    if (!model_) {
        return;
    }
    const auto& nodes = model_->GetNodes();
    local_pose_.reserve(nodes.size());
    for (const auto& node : nodes) {
        local_pose_.push_back(node.transform);
    }
    node_world_transforms_.resize(nodes.size(), glm::mat4(1.0f));
    UpdateWorldTransforms();
}

float SkeletalAnimator::GetDuration() const {
    if (!model_ || animation_index_ >= model_->GetAnimations().size()) {
        return 0.0f;
    }
    return model_->GetAnimations()[animation_index_].duration;
}

glm::mat4 SkeletalAnimator::GetNodeWorldTransform(uint32_t node_index) const {
    if (node_index >= node_world_transforms_.size()) {
        return glm::mat4(1.0f);
    }
    return node_world_transforms_[node_index];
}

bool SkeletalAnimator::BuildSkinMatrices(
    uint32_t skin_index, uint32_t mesh_node_index,
    std::vector<glm::mat4>* matrices) const {
    if (!matrices || !model_ || skin_index >= model_->GetSkins().size()) {
        return false;
    }

    const auto& skin = model_->GetSkins()[skin_index];
    matrices->resize(skin.joints.size(), glm::mat4(1.0f));
    const glm::mat4 inverse_mesh_transform =
        glm::inverse(GetNodeWorldTransform(mesh_node_index));
    for (size_t i = 0; i < skin.joints.size(); ++i) {
        const uint32_t joint_node = skin.joints[i];
        if (joint_node >= node_world_transforms_.size()) {
            continue;
        }
        const glm::mat4 inverse_bind =
            i < skin.inverse_bind_matrices.size()
                ? skin.inverse_bind_matrices[i]
                : glm::mat4(1.0f);
        (*matrices)[i] = inverse_mesh_transform *
                         node_world_transforms_[joint_node] * inverse_bind;
    }
    return true;
}

void SkeletalAnimator::EvaluatePose() {
    if (!model_) {
        return;
    }

    const auto& nodes = model_->GetNodes();
    if (local_pose_.size() != nodes.size()) {
        ResetPose();
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        local_pose_[i] = nodes[i].transform;
    }

    if (animation_index_ < model_->GetAnimations().size()) {
        const auto& animation = model_->GetAnimations()[animation_index_];
        for (const auto& channel : animation.channels) {
            if (channel.node_index >= local_pose_.size() ||
                channel.times.empty() || channel.values.empty()) {
                continue;
            }
            auto& transform = local_pose_[channel.node_index];
            transform.uses_matrix = false;
            const glm::vec4 value = SampleChannel(channel, time_);
            switch (channel.path) {
                case GLTFAnimationPath::Translation:
                    transform.translation = glm::vec3(value);
                    break;
                case GLTFAnimationPath::Rotation:
                    transform.rotation = glm::normalize(glm::quat(
                        value.w, value.x, value.y, value.z));
                    break;
                case GLTFAnimationPath::Scale:
                    transform.scale = glm::vec3(value);
                    break;
            }
        }
    }
    UpdateWorldTransforms();
}

void SkeletalAnimator::UpdateWorldTransforms() {
    if (!model_) {
        return;
    }
    const auto& nodes = model_->GetNodes();
    node_world_transforms_.resize(nodes.size(), glm::mat4(1.0f));

    std::function<void(uint32_t, const glm::mat4&)> update_node;
    update_node = [&](uint32_t node_index, const glm::mat4& parent_transform) {
        if (node_index >= nodes.size() || node_index >= local_pose_.size()) {
            return;
        }
        node_world_transforms_[node_index] =
            parent_transform * local_pose_[node_index].ToMatrix();
        for (uint32_t child : nodes[node_index].children) {
            update_node(child, node_world_transforms_[node_index]);
        }
    };

    const auto& roots = model_->GetSceneRootNodes();
    if (!roots.empty()) {
        for (uint32_t root : roots) {
            update_node(root, glm::mat4(1.0f));
        }
    } else {
        for (uint32_t i = 0; i < nodes.size(); ++i) {
            if (nodes[i].parent_index < 0) {
                update_node(i, glm::mat4(1.0f));
            }
        }
    }
}

glm::vec4 SkeletalAnimator::SampleChannel(
    const GLTFAnimationChannel& channel, float time) const {
    if (time <= channel.times.front()) {
        return channel.values.front();
    }
    if (time >= channel.times.back()) {
        return channel.values.back();
    }

    auto upper = std::upper_bound(channel.times.begin(), channel.times.end(),
                                  time);
    const size_t next_index =
        static_cast<size_t>(upper - channel.times.begin());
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
        glm::vec4 value = CubicHermite(
            channel.values[previous_index],
            channel.out_tangents[previous_index],
            channel.values[next_index], channel.in_tangents[next_index],
            alpha, interval);
        if (channel.path == GLTFAnimationPath::Rotation) {
            const glm::quat rotation =
                glm::normalize(glm::quat(value.w, value.x, value.y, value.z));
            return glm::vec4(rotation.x, rotation.y, rotation.z, rotation.w);
        }
        return value;
    }

    if (channel.path == GLTFAnimationPath::Rotation) {
        const glm::quat previous(
            channel.values[previous_index].w,
            channel.values[previous_index].x,
            channel.values[previous_index].y,
            channel.values[previous_index].z);
        const glm::quat next(
            channel.values[next_index].w, channel.values[next_index].x,
            channel.values[next_index].y, channel.values[next_index].z);
        const glm::quat rotation =
            glm::normalize(glm::slerp(previous, next, alpha));
        return glm::vec4(rotation.x, rotation.y, rotation.z, rotation.w);
    }
    return glm::mix(channel.values[previous_index],
                    channel.values[next_index], alpha);
}

GPUSkinningPalette::~GPUSkinningPalette() {
    Cleanup();
}

bool GPUSkinningPalette::Initialize(IRenderer* renderer, uint32_t frame_count,
                                    uint32_t max_joint_count) {
    Cleanup();
    if (!renderer || frame_count == 0 || max_joint_count == 0) {
        return false;
    }

    renderer_ = renderer;
    max_joint_count_ = max_joint_count;
    std::vector<glm::mat4> identity_matrices(max_joint_count_,
                                             glm::mat4(1.0f));
    buffers_.reserve(frame_count);
    for (uint32_t i = 0; i < frame_count; ++i) {
        BufferHandle buffer = renderer_->CreateBuffer(
            sizeof(glm::mat4) * max_joint_count_, RHIBufferUsage::Storage,
            identity_matrices.data());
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
            renderer_->DestroyBuffer(buffer);
        }
    }
    buffers_.clear();
    renderer_ = nullptr;
    max_joint_count_ = 0;
}

bool GPUSkinningPalette::Update(
    uint32_t frame_index, std::span<const glm::mat4> joint_matrices) {
    if (!renderer_ || frame_index >= buffers_.size() ||
        joint_matrices.size() > max_joint_count_) {
        return false;
    }
    if (joint_matrices.empty()) {
        return true;
    }
    return renderer_->UpdateBuffer(
        buffers_[frame_index], joint_matrices.data(),
        joint_matrices.size_bytes());
}

void GPUSkinningPalette::Bind(MaterialParameters* material,
                              uint32_t frame_index) const {
    if (!material || frame_index >= buffers_.size()) {
        return;
    }
    material->SetBuffer("gJointMatrices", buffers_[frame_index], 0,
                        sizeof(glm::mat4) * max_joint_count_);
}

}  // namespace leisure
