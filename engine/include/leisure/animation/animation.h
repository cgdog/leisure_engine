#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "leisure/render/handles.h"

namespace leisure {

class GLTFModel;
class IRenderer;
class MaterialParameters;

enum class AnimationInterpolation {
    Step,
    Linear,
    CubicSpline,
};

template <typename T>
struct PropertyKeyframe {
    float time = 0.0f;
    T value{};
};

/**
 * @brief CPU keyframe animation for arbitrary properties.
 *
 * Tracks write sampled values through callbacks, so they can animate scene
 * transforms, material parameters, camera values, or application-owned data.
 */
class PropertyAnimator {
public:
    PropertyAnimator() = default;
    ~PropertyAnimator() = default;

    PropertyAnimator(const PropertyAnimator&) = delete;
    PropertyAnimator& operator=(const PropertyAnimator&) = delete;

    template <typename T>
    void AddTrack(std::vector<PropertyKeyframe<T>> keyframes,
                  std::function<void(const T&)> setter,
                  AnimationInterpolation interpolation =
                      AnimationInterpolation::Linear) {
        static_assert(
            std::is_same_v<T, float> || std::is_same_v<T, glm::vec2> ||
                std::is_same_v<T, glm::vec3> ||
                std::is_same_v<T, glm::vec4> ||
                std::is_same_v<T, glm::quat>,
            "PropertyAnimator supports float, vec2, vec3, vec4, and quat tracks");
        if (keyframes.empty() || !setter) {
            return;
        }
        std::sort(keyframes.begin(), keyframes.end(),
                  [](const auto& lhs, const auto& rhs) {
                      return lhs.time < rhs.time;
                  });
        duration_ = std::max(duration_, keyframes.back().time);
        tracks_.push_back(std::make_unique<PropertyTrack<T>>(
            std::move(keyframes), std::move(setter), interpolation));
    }

    void Clear();
    void Play();
    void Pause();
    void Stop();
    void Update(float delta_time);
    void Seek(float time);

    void SetPlaying(bool playing) { playing_ = playing; }
    bool IsPlaying() const { return playing_; }
    void SetLooping(bool looping) { looping_ = looping; }
    bool IsLooping() const { return looping_; }
    void SetSpeed(float speed) { speed_ = speed; }
    float GetSpeed() const { return speed_; }
    float GetTime() const { return time_; }
    float GetDuration() const { return duration_; }

private:
    class PropertyTrackBase {
    public:
        virtual ~PropertyTrackBase() = default;
        virtual void Apply(float time) const = 0;
    };

    template <typename T>
    class PropertyTrack final : public PropertyTrackBase {
    public:
        PropertyTrack(std::vector<PropertyKeyframe<T>> keyframes,
                      std::function<void(const T&)> setter,
                      AnimationInterpolation interpolation)
            : keyframes_(std::move(keyframes)),
              setter_(std::move(setter)),
              interpolation_(interpolation) {}

        void Apply(float time) const override {
            if (keyframes_.empty()) {
                return;
            }
            if (time <= keyframes_.front().time) {
                setter_(keyframes_.front().value);
                return;
            }
            if (time >= keyframes_.back().time) {
                setter_(keyframes_.back().value);
                return;
            }

            auto upper = std::upper_bound(
                keyframes_.begin(), keyframes_.end(), time,
                [](float sample_time, const PropertyKeyframe<T>& keyframe) {
                    return sample_time < keyframe.time;
                });
            const auto& next = *upper;
            const auto& previous = *(upper - 1);
            if (interpolation_ == AnimationInterpolation::Step) {
                setter_(previous.value);
                return;
            }

            const float interval = next.time - previous.time;
            const float alpha = interval > 0.0f
                                    ? (time - previous.time) / interval
                                    : 0.0f;
            if constexpr (std::is_same_v<T, glm::quat>) {
                setter_(glm::normalize(
                    glm::slerp(previous.value, next.value, alpha)));
            } else {
                setter_(previous.value + (next.value - previous.value) * alpha);
            }
        }

    private:
        std::vector<PropertyKeyframe<T>> keyframes_;
        std::function<void(const T&)> setter_;
        AnimationInterpolation interpolation_;
    };

    void Apply();

    std::vector<std::unique_ptr<PropertyTrackBase>> tracks_;
    float time_ = 0.0f;
    float duration_ = 0.0f;
    float speed_ = 1.0f;
    bool playing_ = false;
    bool looping_ = true;
};

struct GLTFNodeTransform {
    glm::vec3 translation = glm::vec3(0.0f);
    glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale = glm::vec3(1.0f);
    glm::mat4 matrix = glm::mat4(1.0f);
    bool uses_matrix = false;

    glm::mat4 ToMatrix() const;
};

struct GLTFNodeData {
    std::string name;
    int32_t parent_index = -1;
    std::vector<uint32_t> children;
    int32_t mesh_index = -1;
    int32_t skin_index = -1;
    GLTFNodeTransform transform;
};

struct GLTFSkin {
    std::string name;
    int32_t skeleton_root = -1;
    std::vector<uint32_t> joints;
    std::vector<glm::mat4> inverse_bind_matrices;
};

enum class GLTFAnimationPath {
    Translation,
    Rotation,
    Scale,
};

struct GLTFAnimationChannel {
    uint32_t node_index = 0;
    GLTFAnimationPath path = GLTFAnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
    std::vector<float> times;
    std::vector<glm::vec4> values;
    std::vector<glm::vec4> in_tangents;
    std::vector<glm::vec4> out_tangents;
};

struct GLTFAnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<GLTFAnimationChannel> channels;
};

/**
 * @brief Evaluates glTF node animation on the CPU and produces GPU skin matrices.
 */
class SkeletalAnimator {
public:
    explicit SkeletalAnimator(std::shared_ptr<const GLTFModel> model);

    bool SetAnimation(uint32_t animation_index);
    bool SetAnimation(const std::string& animation_name);
    void SetPlaying(bool playing) { playing_ = playing; }
    bool IsPlaying() const { return playing_; }
    void SetLooping(bool looping) { looping_ = looping; }
    bool IsLooping() const { return looping_; }
    void SetSpeed(float speed) { speed_ = speed; }
    float GetSpeed() const { return speed_; }
    void Seek(float time);
    void Update(float delta_time);
    void ResetPose();

    uint32_t GetAnimationIndex() const { return animation_index_; }
    float GetTime() const { return time_; }
    float GetDuration() const;
    const std::vector<glm::mat4>& GetNodeWorldTransforms() const {
        return node_world_transforms_;
    }
    glm::mat4 GetNodeWorldTransform(uint32_t node_index) const;

    bool BuildSkinMatrices(uint32_t skin_index, uint32_t mesh_node_index,
                           std::vector<glm::mat4>* matrices) const;

private:
    void EvaluatePose();
    void UpdateWorldTransforms();
    glm::vec4 SampleChannel(const GLTFAnimationChannel& channel,
                            float time) const;

    std::shared_ptr<const GLTFModel> model_;
    std::vector<GLTFNodeTransform> local_pose_;
    std::vector<glm::mat4> node_world_transforms_;
    uint32_t animation_index_ = 0;
    float time_ = 0.0f;
    float speed_ = 1.0f;
    bool playing_ = true;
    bool looping_ = true;
};

/**
 * @brief Per-frame GPU storage buffers containing one skin's joint matrices.
 */
class GPUSkinningPalette {
public:
    GPUSkinningPalette() = default;
    ~GPUSkinningPalette();

    GPUSkinningPalette(const GPUSkinningPalette&) = delete;
    GPUSkinningPalette& operator=(const GPUSkinningPalette&) = delete;

    bool Initialize(IRenderer* renderer, uint32_t frame_count,
                    uint32_t max_joint_count);
    void Cleanup();
    bool Update(uint32_t frame_index,
                std::span<const glm::mat4> joint_matrices);
    void Bind(MaterialParameters* material, uint32_t frame_index) const;

    uint32_t GetFrameCount() const {
        return static_cast<uint32_t>(buffers_.size());
    }
    uint32_t GetMaxJointCount() const { return max_joint_count_; }

private:
    IRenderer* renderer_ = nullptr;
    std::vector<BufferHandle> buffers_;
    uint32_t max_joint_count_ = 0;
};

}  // namespace leisure
