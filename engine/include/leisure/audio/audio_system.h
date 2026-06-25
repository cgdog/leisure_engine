#pragma once

#include <memory>

#include "leisure/audio/audio_listener_component.h"
#include "leisure/audio/audio_source_component.h"
#include "leisure/audio/audio_types.h"

namespace leisure {

class AudioSystem {
public:
    AudioSystem();
    ~AudioSystem();

    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    bool Initialize(const AudioSystemConfig& config = {});
    void Shutdown();
    void Update();
    bool IsInitialized() const;

    std::shared_ptr<AudioSourceComponent> CreateSource(
        const AudioSourceDesc& desc);
    std::shared_ptr<AudioSourceComponent> PlayOneShot(
        const AudioSourceDesc& desc);
    std::shared_ptr<AudioSourceComponent> PlayMusic(
        const std::string& path, bool loop = true,
        float fade_in_seconds = 0.0f);
    void StopMusic(float fade_out_seconds = 0.0f);

    std::shared_ptr<AudioListenerComponent> CreateListener(
        uint32_t listener_index = 0);

    void SetMasterVolume(float volume);
    void SetBusVolume(AudioBus bus, float volume);
    float GetMasterVolume() const;
    float GetBusVolume(AudioBus bus) const;

    AudioDebugSnapshot GetDebugSnapshot() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
