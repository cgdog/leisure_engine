#pragma once

#include <memory>
#include <string>

#include <leisure/math/math.h>

#include "leisure/audio/audio_types.h"

namespace leisure {

class AudioSystem;
class Transform;

/** Mutable playback and spatial state for a source owned by AudioSystem. */
class AudioSourceComponent {
public:
    /** Stops playback and releases the backend source. */
    ~AudioSourceComponent();

    AudioSourceComponent(const AudioSourceComponent&) = delete;
    AudioSourceComponent& operator=(const AudioSourceComponent&) = delete;

    /** Returns whether the owning AudioSystem still recognizes this source. */
    bool IsValid() const;
    /** Starts or resumes playback with an optional fade from silence. */
    bool Play(float fade_in_seconds = 0.0f);
    /** Pauses playback without resetting the cursor. */
    void Pause();
    /** Stops playback and resets the cursor. */
    void Stop();
    /** Fades to a target linear gain over the requested duration. */
    void FadeTo(float gain, float duration_seconds);
    /** Fades to silence and optionally stops after completion. */
    void FadeOut(float duration_seconds, bool stop_after_fade = true);

    /** Enables or disables end-of-stream looping. */
    void SetLooping(bool looping);
    /** Returns whether playback loops. */
    bool IsLooping() const;
    /** Returns whether the source is currently playing. */
    bool IsPlaying() const;
    /** Returns whether a non-looping source reached the end. */
    bool IsAtEnd() const;

    /** Sets linear source gain. */
    void SetVolume(float volume);
    /** Returns linear source gain. */
    float GetVolume() const;
    /** Sets playback-rate multiplier. */
    void SetPitch(float pitch);
    /** Returns playback-rate multiplier. */
    float GetPitch() const;

    /** Changes between two-dimensional and spatial playback. */
    void SetSpatialMode(AudioSpatialMode mode);
    /** Returns the current spatial playback mode. */
    AudioSpatialMode GetSpatialMode() const;
    /** Sets world-space source position. */
    void SetPosition(const Vec3& position);
    /** Returns world-space source position. */
    Vec3 GetPosition() const;
    /** Sets world-space source velocity for Doppler processing. */
    void SetVelocity(const Vec3& velocity);
    /** Sets minimum and maximum attenuation distances. */
    void SetDistanceRange(float minimum, float maximum);
    /** Selects the distance attenuation curve. */
    void SetAttenuationModel(AudioAttenuationModel model);
    /** Copies world position from a Transform. */
    void SyncFromTransform(const Transform& transform);

    /** Returns playback cursor in seconds. */
    float GetCursorSeconds() const;
    /** Returns total source duration in seconds, if known. */
    float GetLengthSeconds() const;
    /** Returns the source asset path. */
    const std::string& GetPath() const;
    /** Returns the diagnostic source name. */
    const std::string& GetDebugName() const;
    /** Returns the mixer bus receiving this source. */
    AudioBus GetBus() const;
    /** Returns whether the asset is decoded incrementally. */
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
