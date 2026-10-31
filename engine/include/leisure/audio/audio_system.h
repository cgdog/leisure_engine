#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

#include "leisure/audio/audio_listener_component.h"
#include "leisure/audio/audio_source_component.h"
#include "leisure/audio/audio_types.h"

namespace leisure {

class ResourceLocator;

/** Invalid slot index shared by all audio handles. */
inline constexpr uint32_t kInvalidAudioHandleIndex =
    std::numeric_limits<uint32_t>::max();

/** Generational identifier used internally by public audio handles. */
struct AudioObjectId {
    /** Slot index, or kInvalidAudioHandleIndex. */
    uint32_t index = kInvalidAudioHandleIndex;
    /** Nonzero generation that rejects stale handles. */
    uint32_t generation = 0;

    /** Returns whether the identifier has a usable index and generation. */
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

/** Opaque generational handle to an AudioSourceComponent. */
struct AudioSourceHandle {
    /** Underlying generational object identifier. */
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

/** Opaque generational handle to an AudioListenerComponent. */
struct AudioListenerHandle {
    /** Underlying generational object identifier. */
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

/** Owns the audio device, mixer buses, sources, and spatial listeners. */
class AudioSystem {
public:
    /** Creates an uninitialized audio system. */
    AudioSystem();
    /** Stops playback and releases all audio resources. */
    ~AudioSystem();

    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    /**
     * Opens the default output device and binds logical audio resolution.
     *
     * @param config Output device and listener settings.
     * @param resource_locator Locator that must outlive this audio system.
     */
    bool Initialize(const AudioSystemConfig& config,
                    const ResourceLocator& resource_locator);
    /** Stops all sources and closes the output device. */
    void Shutdown();
    /** Advances fades, streaming state, and deferred destruction. */
    void Update();
    /** Returns whether initialization completed successfully. */
    bool IsInitialized() const;

    /**
     * Creates a persistent source without necessarily starting playback.
     * Mounted physical paths support Unicode, including Windows roots outside
     * the active ANSI code page. Invalid or undecodable audio returns no handle.
     */
    AudioSourceHandle CreateSource(const AudioSourceDesc& desc);
    /** Creates and starts a source intended for automatic cleanup. */
    AudioSourceHandle PlayOneShot(const AudioSourceDesc& desc);
    /** Starts streamed music, replacing the current music source. */
    AudioSourceHandle PlayMusic(
        const std::string& path, bool loop = true,
        float fade_in_seconds = 0.0f);
    /** Resolves a live source handle, or returns nullptr. */
    AudioSourceComponent* GetSource(AudioSourceHandle handle);
    /** Resolves a live source handle, or returns nullptr. */
    const AudioSourceComponent* GetSource(AudioSourceHandle handle) const;
    /** Stops and destroys a source identified by a live handle. */
    void DestroySource(AudioSourceHandle handle);
    /** Stops current music immediately or after a fade. */
    void StopMusic(float fade_out_seconds = 0.0f);

    /** Creates a spatial listener at the requested backend listener index. */
    AudioListenerHandle CreateListener(uint32_t listener_index = 0);
    /** Resolves a live listener handle, or returns nullptr. */
    AudioListenerComponent* GetListener(AudioListenerHandle handle);
    /** Resolves a live listener handle, or returns nullptr. */
    const AudioListenerComponent* GetListener(
        AudioListenerHandle handle) const;
    /** Destroys a listener identified by a live handle. */
    void DestroyListener(AudioListenerHandle handle);

    /** Sets master mixer gain. */
    void SetMasterVolume(float volume);
    /** Sets gain for one logical mixer bus. */
    void SetBusVolume(AudioBus bus, float volume);
    /** Returns master mixer gain. */
    float GetMasterVolume() const;
    /** Returns gain for one logical mixer bus. */
    float GetBusVolume(AudioBus bus) const;

    /** Captures device, mixer, and source state for debug tooling. */
    AudioDebugSnapshot GetDebugSnapshot() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
