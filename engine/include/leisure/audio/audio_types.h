#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <leisure/math/math.h>

namespace leisure {

/** Mixer buses whose gain can be controlled independently. */
enum class AudioBus : uint8_t {
    Music,
    Sfx,
    UI,
};

/** Selects screen-independent or listener-relative spatial playback. */
enum class AudioSpatialMode : uint8_t {
    TwoDimensional,
    ThreeDimensional,
};

/** Distance attenuation curve used by three-dimensional sources. */
enum class AudioAttenuationModel : uint8_t {
    None,
    Inverse,
    Linear,
    Exponential,
};

/** Audio device settings used during AudioSystem initialization. */
struct AudioSystemConfig {
    /** Output sample rate, or 0 to use the device default. */
    uint32_t sample_rate = 0;
    /** Output channel count, or 0 to use the device default. */
    uint32_t channels = 0;
    /** Number of independently addressable spatial listeners. */
    uint32_t listener_count = 1;
};

/** Complete creation parameters for an audio source. */
struct AudioSourceDesc {
    /** Logical audio resource identifier resolved before backend loading. */
    std::string path;
    /** Human-readable name used by diagnostics. */
    std::string debug_name;
    /** Mixer bus receiving this source. */
    AudioBus bus = AudioBus::Sfx;
    /** Two-dimensional or listener-relative playback mode. */
    AudioSpatialMode spatial_mode = AudioSpatialMode::TwoDimensional;
    /** Distance curve used for three-dimensional playback. */
    AudioAttenuationModel attenuation = AudioAttenuationModel::Inverse;
    /** Streams encoded audio instead of decoding the entire asset. */
    bool streaming = false;
    /** Restarts playback when the end is reached. */
    bool loop = false;
    /** Starts playback immediately after successful creation. */
    bool play_on_create = false;
    /** Linear source gain. */
    float volume = 1.0f;
    /** Playback-rate multiplier. */
    float pitch = 1.0f;
    /** Distance inside which attenuation is not applied. */
    float min_distance = 1.0f;
    /** Distance at which attenuation reaches its minimum. */
    float max_distance = 100.0f;
    /** Initial world position for a three-dimensional source. */
    Vec3 position = Vec3(0.0f);
    /** Initial world velocity used for Doppler processing. */
    Vec3 velocity = Vec3(0.0f);
};

/** Read-only source state included in AudioDebugSnapshot. */
struct AudioSourceDebugInfo {
    /** Source debug name. */
    std::string name;
    /** Logical audio resource identifier. */
    std::string path;
    /** Current mixer bus. */
    AudioBus bus = AudioBus::Sfx;
    /** Current spatial playback mode. */
    AudioSpatialMode spatial_mode = AudioSpatialMode::TwoDimensional;
    /** Whether the source decodes incrementally. */
    bool streaming = false;
    /** Whether playback loops at end of stream. */
    bool looping = false;
    /** Whether the source is currently advancing. */
    bool playing = false;
    /** Current linear source gain. */
    float volume = 1.0f;
    /** Playback cursor in seconds. */
    float cursor_seconds = 0.0f;
    /** Total decoded duration in seconds, if known. */
    float length_seconds = 0.0f;
    /** Current world position. */
    Vec3 position = Vec3(0.0f);
};

/** Snapshot of audio device, mixer, and source state for tooling. */
struct AudioDebugSnapshot {
    /** Whether AudioSystem currently owns an active device. */
    bool initialized = false;
    /** Backend implementation name. */
    std::string backend_name;
    /** Human-readable output-device name. */
    std::string device_name;
    /** Active output sample rate. */
    uint32_t sample_rate = 0;
    /** Active output channel count. */
    uint32_t channels = 0;
    /** Master mixer gain. */
    float master_volume = 1.0f;
    /** Music bus gain. */
    float music_volume = 1.0f;
    /** Sound-effects bus gain. */
    float sfx_volume = 1.0f;
    /** User-interface bus gain. */
    float ui_volume = 1.0f;
    /** State of every live source. */
    std::vector<AudioSourceDebugInfo> sources;
};

}  // namespace leisure
