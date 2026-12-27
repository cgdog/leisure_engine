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

#include <leisure/math/math.h>

#include "leisure/render/handles.h"

namespace leisure {

class ModelResource;
class IRenderer;
class MaterialParameters;

/** Sampling mode between adjacent animation keyframes. */
enum class AnimationInterpolation {
    Step,
    Linear,
    CubicSpline,
};

/** Timestamped value in a PropertyAnimator track. */
template <typename T>
struct PropertyKeyframe {
    /** Track-local time in seconds. */
    float time = 0.0f;
    /** Value applied at time. */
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
    /** Creates an empty animator. */
    PropertyAnimator() = default;
    ~PropertyAnimator() = default;

    PropertyAnimator(const PropertyAnimator&) = delete;
    PropertyAnimator& operator=(const PropertyAnimator&) = delete;

    /** Adds a sorted callback-backed track for a supported value type. */
    template <typename T>
    void AddTrack(std::vector<PropertyKeyframe<T>> keyframes,
                  std::function<void(const T&)> setter,
                  AnimationInterpolation interpolation =
                      AnimationInterpolation::Linear) {
        static_assert(
            std::is_same_v<T, float> || std::is_same_v<T, Vec2> ||
                std::is_same_v<T, Vec3> ||
                std::is_same_v<T, Vec4> ||
                std::is_same_v<T, Quat>,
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

    /** Removes tracks and resets duration/time. */
    void Clear();
    /** Starts/resumes, pauses, or stops playback. */
    void Play();
    void Pause();
    void Stop();
    /** Advances playback and applies every track. */
    void Update(float delta_time);
    /** Moves to a specific track time and immediately applies values. */
    void Seek(float time);

    /** Controls and queries playback, looping, and speed. */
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
            if constexpr (std::is_same_v<T, Quat>) {
                setter_(Normalize(
                    Slerp(previous.value, next.value, alpha)));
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

/** model node TRS or explicit matrix representation. */
struct ModelNodeTransform {
    Vec3 translation = Vec3(0.0f);
    Quat rotation = Quat(1.0f, 0.0f, 0.0f, 0.0f);
    Vec3 scale = Vec3(1.0f);
    Mat4 matrix = Mat4(1.0f);
    bool uses_matrix = false;

    /** Returns explicit matrix or composed translation/rotation/scale. */
    Mat4 ToMatrix() const;
};

/** model hierarchy, mesh/skin references, and rest transform for one node. */
struct ModelNodeData {
    std::string name;
    int32_t parent_index = -1;
    std::vector<uint32_t> children;
    int32_t mesh_index = -1;
    int32_t skin_index = -1;
    ModelNodeTransform transform;
};

/** model skeleton root, joints, and inverse bind matrices. */
struct ModelSkin {
    std::string name;
    int32_t skeleton_root = -1;
    std::vector<uint32_t> joints;
    std::vector<Mat4> inverse_bind_matrices;
};

/** Node property targeted by a model animation channel. */
enum class ModelAnimationPath {
    Translation,
    Rotation,
    Scale,
};

/** Sample times, values, and optional cubic tangents for one node property. */
struct ModelAnimationChannel {
    uint32_t node_index = 0;
    ModelAnimationPath path = ModelAnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
    std::vector<float> times;
    std::vector<Vec4> values;
    std::vector<Vec4> in_tangents;
    std::vector<Vec4> out_tangents;
};

/** Named collection of channels sharing a duration. */
struct ModelAnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<ModelAnimationChannel> channels;
};

/**
 * @brief Evaluates model node animation on the CPU and produces GPU skin matrices.
 */
class SkeletalAnimator {
public:
    /** Creates an animator referencing model animation and hierarchy data. */
    explicit SkeletalAnimator(const ModelResource* model);
    explicit SkeletalAnimator(const ModelResource& model)
        : SkeletalAnimator(&model) {}

    /** Selects a clip by index or name and resets its playback time. */
    bool SetAnimation(uint32_t animation_index);
    bool SetAnimation(const std::string& animation_name);
    /** Restricts playback to a validated sub-range of the selected clip. */
    bool SetPlaybackRange(float start_time, float end_time);
    /** Restores playback across the selected clip's complete duration. */
    void ClearPlaybackRange();
    /** Controls and queries clip playback, looping, and speed. */
    void SetPlaying(bool playing) { playing_ = playing; }
    bool IsPlaying() const { return playing_; }
    void SetLooping(bool looping) { looping_ = looping; }
    bool IsLooping() const { return looping_; }
    void SetSpeed(float speed) { speed_ = speed; }
    float GetSpeed() const { return speed_; }
    /**
     * Smooths a non-seamless looping clip toward the pose on the opposite
     * playback boundary. Zero preserves authored sampling and the legacy hard
     * wrap. The effective duration is capped at half the playback range.
     */
    void SetLoopBlendDuration(float duration);
    float GetLoopBlendDuration() const { return loop_blend_duration_; }
    /** Seeks, advances, or resets the evaluated pose. */
    void Seek(float time);
    void Update(float delta_time);
    void ResetPose();

    /**
     * Applies a persistent multiplicative scale to one animated model node.
     * The multiplier is evaluated after clip sampling, so applications can
     * layer procedural body-part proportions over an authored animation.
     * Explicit-matrix nodes are rejected because they have no safe TRS base.
     */
    bool SetNodeScaleMultiplier(uint32_t node_index,
                                const Vec3& multiplier);
    /**
     * Scales one node's authored translational motion around its rest position.
     * Zero removes root motion by locking the node to its rest translation,
     * one preserves the clip, and values above one exaggerate its motion. The
     * value is clamped to a safe range; explicit-matrix nodes are rejected.
     */
    bool SetNodeTranslationAmplitude(uint32_t node_index, float amplitude);
    /**
     * Scales one node's authored rotational motion around its rest rotation.
     * Zero freezes the node at rest, one preserves the clip, and values above
     * one exaggerate its motion. The value is clamped to a safe range;
     * explicit-matrix nodes are rejected.
     */
    bool SetNodeRotationAmplitude(uint32_t node_index, float amplitude);
    /** Clears all procedural pose modifiers while preserving playback state. */
    void ClearNodePoseModifiers();

    /** Returns current clip index, time, and duration. */
    uint32_t GetAnimationIndex() const { return animation_index_; }
    float GetTime() const { return time_; }
    float GetDuration() const;
    /** Returns all evaluated node world transforms. */
    const std::vector<Mat4>& GetNodeWorldTransforms() const {
        return node_world_transforms_;
    }
    Mat4 GetNodeWorldTransform(uint32_t node_index) const;

    /** Builds joint matrices relative to a skinned mesh node. */
    bool BuildSkinMatrices(uint32_t skin_index, uint32_t mesh_node_index,
                           std::vector<Mat4>* matrices) const;

private:
    void EvaluatePose();
    void UpdateWorldTransforms();
    Vec4 SampleChannel(const ModelAnimationChannel& channel,
                            float time) const;
    void ApplyAnimationClip(const ModelAnimationClip& animation);
    void ApplyNodePoseModifiers();

    const ModelResource* model_ = nullptr;
    std::vector<ModelNodeTransform> local_pose_;
    std::vector<Mat4> node_world_transforms_;
    std::vector<Vec3> node_scale_multipliers_;
    std::vector<float> node_translation_amplitudes_;
    std::vector<float> node_rotation_amplitudes_;
    uint32_t animation_index_ = 0;
    float time_ = 0.0f;
    float playback_start_time_ = 0.0f;
    float playback_end_time_ = -1.0f;
    float loop_blend_duration_ = 0.0f;
    float speed_ = 1.0f;
    bool playing_ = true;
    bool looping_ = true;
};

/**
 * @brief Per-frame GPU storage buffers containing one skin's joint matrices.
 */
class GPUSkinningPalette {
public:
    /** Creates an uninitialized palette. */
    GPUSkinningPalette() = default;
    ~GPUSkinningPalette();

    GPUSkinningPalette(const GPUSkinningPalette&) = delete;
    GPUSkinningPalette& operator=(const GPUSkinningPalette&) = delete;

    /** Allocates one joint-matrix storage buffer per frame slot. */
    bool Initialize(IRenderer* renderer, uint32_t frame_count,
                    uint32_t max_joint_count);
    /** Invalidates the palette and retires its buffers after GPU completion.
     * Detach material bindings that could be read by an unsubmitted draw first.
     */
    void Cleanup();
    /** Uploads joint matrices for one frame slot. */
    bool Update(uint32_t frame_index,
                std::span<const Mat4> joint_matrices);
    /** Binds one frame's palette buffer to material parameters. */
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
