#pragma once

#include <memory>
#include <string>

#include <glm/glm.hpp>

#include "leisure/audio/audio_types.h"

namespace leisure {

class AudioSystem;
class Transform;

class AudioSourceComponent {
public:
    ~AudioSourceComponent();

    AudioSourceComponent(const AudioSourceComponent&) = delete;
    AudioSourceComponent& operator=(const AudioSourceComponent&) = delete;

    bool IsValid() const;
    bool Play(float fade_in_seconds = 0.0f);
    void Pause();
    void Stop();
    void FadeTo(float gain, float duration_seconds);
    void FadeOut(float duration_seconds, bool stop_after_fade = true);

    void SetLooping(bool looping);
    bool IsLooping() const;
    bool IsPlaying() const;
    bool IsAtEnd() const;

    void SetVolume(float volume);
    float GetVolume() const;
    void SetPitch(float pitch);
    float GetPitch() const;

    void SetSpatialMode(AudioSpatialMode mode);
    AudioSpatialMode GetSpatialMode() const;
    void SetPosition(const glm::vec3& position);
    glm::vec3 GetPosition() const;
    void SetVelocity(const glm::vec3& velocity);
    void SetDistanceRange(float minimum, float maximum);
    void SetAttenuationModel(AudioAttenuationModel model);
    void SyncFromTransform(const Transform& transform);

    float GetCursorSeconds() const;
    float GetLengthSeconds() const;
    const std::string& GetPath() const;
    const std::string& GetDebugName() const;
    AudioBus GetBus() const;
    bool IsStreaming() const;

private:
    struct Impl;

    explicit AudioSourceComponent(std::unique_ptr<Impl> impl);
    void Update();
    void Invalidate();

    std::unique_ptr<Impl> impl_;

    friend class AudioSystem;
};

}  // namespace leisure
