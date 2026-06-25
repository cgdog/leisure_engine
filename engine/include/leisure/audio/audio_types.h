#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace leisure {

enum class AudioBus : uint8_t {
    Music,
    Sfx,
    UI,
};

enum class AudioSpatialMode : uint8_t {
    TwoDimensional,
    ThreeDimensional,
};

enum class AudioAttenuationModel : uint8_t {
    None,
    Inverse,
    Linear,
    Exponential,
};

struct AudioSystemConfig {
    uint32_t sample_rate = 0;
    uint32_t channels = 0;
    uint32_t listener_count = 1;
};

struct AudioSourceDesc {
    std::string path;
    std::string debug_name;
    AudioBus bus = AudioBus::Sfx;
    AudioSpatialMode spatial_mode = AudioSpatialMode::TwoDimensional;
    AudioAttenuationModel attenuation = AudioAttenuationModel::Inverse;
    bool streaming = false;
    bool loop = false;
    bool play_on_create = false;
    float volume = 1.0f;
    float pitch = 1.0f;
    float min_distance = 1.0f;
    float max_distance = 100.0f;
    glm::vec3 position = glm::vec3(0.0f);
    glm::vec3 velocity = glm::vec3(0.0f);
};

struct AudioSourceDebugInfo {
    std::string name;
    std::string path;
    AudioBus bus = AudioBus::Sfx;
    AudioSpatialMode spatial_mode = AudioSpatialMode::TwoDimensional;
    bool streaming = false;
    bool looping = false;
    bool playing = false;
    float volume = 1.0f;
    float cursor_seconds = 0.0f;
    float length_seconds = 0.0f;
    glm::vec3 position = glm::vec3(0.0f);
};

struct AudioDebugSnapshot {
    bool initialized = false;
    std::string backend_name;
    std::string device_name;
    uint32_t sample_rate = 0;
    uint32_t channels = 0;
    float master_volume = 1.0f;
    float music_volume = 1.0f;
    float sfx_volume = 1.0f;
    float ui_volume = 1.0f;
    std::vector<AudioSourceDebugInfo> sources;
};

}  // namespace leisure
