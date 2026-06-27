#pragma once

#include <memory>

#include <leisure/math/math.h>

namespace leisure {

class AudioSystem;
class Transform;

class AudioListenerComponent {
public:
    ~AudioListenerComponent();

    AudioListenerComponent(const AudioListenerComponent&) = delete;
    AudioListenerComponent& operator=(const AudioListenerComponent&) = delete;

    bool IsValid() const;
    void SetEnabled(bool enabled);
    bool IsEnabled() const;
    void SetPosition(const Vec3& position);
    void SetVelocity(const Vec3& velocity);
    void SetOrientation(const Vec3& forward, const Vec3& up);
    void SyncFromTransform(const Transform& transform);

private:
    struct Impl;

    explicit AudioListenerComponent(std::unique_ptr<Impl> impl);
    void Invalidate();

    std::unique_ptr<Impl> impl_;

    friend class AudioSystem;
};

}  // namespace leisure
