#pragma once

#include <memory>

#include <leisure/math/math.h>

namespace leisure {

class AudioSystem;
class Transform;

/** Mutable spatial-listener state owned by AudioSystem. */
class AudioListenerComponent {
public:
    /** Releases this listener from its owning system. */
    ~AudioListenerComponent();

    AudioListenerComponent(const AudioListenerComponent&) = delete;
    AudioListenerComponent& operator=(const AudioListenerComponent&) = delete;

    /** Returns whether the owning AudioSystem still recognizes this listener. */
    bool IsValid() const;
    /** Enables or disables spatial processing for this listener. */
    void SetEnabled(bool enabled);
    /** Returns whether this listener contributes to spatialization. */
    bool IsEnabled() const;
    /** Sets world-space listener position. */
    void SetPosition(const Vec3& position);
    /** Sets world-space listener velocity for Doppler processing. */
    void SetVelocity(const Vec3& velocity);
    /** Sets normalized forward and up orientation vectors. */
    void SetOrientation(const Vec3& forward, const Vec3& up);
    /** Copies world position and orientation from a Transform. */
    void SyncFromTransform(const Transform& transform);

private:
    struct Impl;

    explicit AudioListenerComponent(std::unique_ptr<Impl> impl);
    void Invalidate();

    std::unique_ptr<Impl> impl_;

    friend class AudioSystem;
};

}  // namespace leisure
