#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

#include "leisure/audio/audio_listener_component.h"
#include "leisure/audio/audio_source_component.h"
#include "leisure/audio/audio_types.h"

namespace leisure {

inline constexpr uint32_t kInvalidAudioHandleIndex =
    std::numeric_limits<uint32_t>::max();

struct AudioObjectId {
    uint32_t index = kInvalidAudioHandleIndex;
    uint32_t generation = 0;

    bool IsValid() const {
        return index != kInvalidAudioHandleIndex && generation != 0;
    }
};

inline bool operator==(const AudioObjectId& lhs,
                       const AudioObjectId& rhs) {
    return lhs.index == rhs.index && lhs.generation == rhs.generation;
}

inline bool operator!=(const AudioObjectId& lhs,
                       const AudioObjectId& rhs) {
    return !(lhs == rhs);
}

struct AudioSourceHandle {
    AudioObjectId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const AudioSourceHandle& lhs,
                       const AudioSourceHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const AudioSourceHandle& lhs,
                       const AudioSourceHandle& rhs) {
    return !(lhs == rhs);
}

struct AudioListenerHandle {
    AudioObjectId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const AudioListenerHandle& lhs,
                       const AudioListenerHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const AudioListenerHandle& lhs,
                       const AudioListenerHandle& rhs) {
    return !(lhs == rhs);
}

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

    AudioSourceHandle CreateSource(const AudioSourceDesc& desc);
    AudioSourceHandle PlayOneShot(const AudioSourceDesc& desc);
    AudioSourceHandle PlayMusic(
        const std::string& path, bool loop = true,
        float fade_in_seconds = 0.0f);
    AudioSourceComponent* GetSource(AudioSourceHandle handle);
    const AudioSourceComponent* GetSource(AudioSourceHandle handle) const;
    void DestroySource(AudioSourceHandle handle);
    void StopMusic(float fade_out_seconds = 0.0f);

    AudioListenerHandle CreateListener(uint32_t listener_index = 0);
    AudioListenerComponent* GetListener(AudioListenerHandle handle);
    const AudioListenerComponent* GetListener(
        AudioListenerHandle handle) const;
    void DestroyListener(AudioListenerHandle handle);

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
