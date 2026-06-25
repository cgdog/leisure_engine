#include "leisure/audio/audio_system.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <utility>
#include <vector>

#include <miniaudio.h>
#include <spdlog/spdlog.h>

#include "leisure/core/transform.h"

namespace leisure {
namespace {

float ClampVolume(float volume) {
    return std::clamp(volume, 0.0f, 1.0f);
}

ma_attenuation_model ToMiniaudioAttenuation(
    AudioAttenuationModel model) {
    switch (model) {
        case AudioAttenuationModel::None:
            return ma_attenuation_model_none;
        case AudioAttenuationModel::Linear:
            return ma_attenuation_model_linear;
        case AudioAttenuationModel::Exponential:
            return ma_attenuation_model_exponential;
        case AudioAttenuationModel::Inverse:
        default:
            return ma_attenuation_model_inverse;
    }
}

std::string DefaultDebugName(const AudioSourceDesc& desc) {
    if (!desc.debug_name.empty()) {
        return desc.debug_name;
    }
    const std::filesystem::path path(desc.path);
    return path.filename().string();
}

}  // namespace

struct AudioSourceComponent::Impl {
    ma_sound sound{};
    bool initialized = false;
    AudioSourceDesc desc;
    float volume = 1.0f;
    std::chrono::steady_clock::time_point fade_stop_time;
    bool stop_after_fade = false;
};

struct AudioListenerComponent::Impl {
    ma_engine* engine = nullptr;
    uint32_t index = 0;
    bool enabled = true;
};

struct AudioSystem::Impl {
    ma_engine engine{};
    bool initialized = false;
    ma_sound_group music_group{};
    ma_sound_group sfx_group{};
    ma_sound_group ui_group{};
    bool music_group_initialized = false;
    bool sfx_group_initialized = false;
    bool ui_group_initialized = false;
    AudioSystemConfig config;
    float master_volume = 1.0f;
    float music_volume = 1.0f;
    float sfx_volume = 1.0f;
    float ui_volume = 1.0f;
    std::vector<std::weak_ptr<AudioSourceComponent>> sources;
    std::vector<std::shared_ptr<AudioSourceComponent>> one_shots;
    std::vector<std::weak_ptr<AudioListenerComponent>> listeners;
    std::shared_ptr<AudioSourceComponent> music;

    ma_sound_group* GroupForBus(AudioBus bus) {
        switch (bus) {
            case AudioBus::Music:
                return &music_group;
            case AudioBus::UI:
                return &ui_group;
            case AudioBus::Sfx:
            default:
                return &sfx_group;
        }
    }
};

AudioSourceComponent::AudioSourceComponent(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

AudioSourceComponent::~AudioSourceComponent() {
    Invalidate();
}

bool AudioSourceComponent::IsValid() const {
    return impl_ && impl_->initialized;
}

bool AudioSourceComponent::Play(float fade_in_seconds) {
    if (!IsValid()) {
        return false;
    }
    impl_->stop_after_fade = false;
    if (ma_sound_at_end(&impl_->sound)) {
        ma_sound_seek_to_pcm_frame(&impl_->sound, 0);
    }
    if (fade_in_seconds > 0.0f) {
        ma_sound_set_fade_in_milliseconds(
            &impl_->sound, 0.0f, 1.0f,
            static_cast<ma_uint64>(fade_in_seconds * 1000.0f));
    } else {
        ma_sound_set_fade_in_milliseconds(
            &impl_->sound, 1.0f, 1.0f, 0);
    }
    return ma_sound_start(&impl_->sound) == MA_SUCCESS;
}

void AudioSourceComponent::Pause() {
    if (IsValid()) {
        impl_->stop_after_fade = false;
        ma_sound_stop(&impl_->sound);
    }
}

void AudioSourceComponent::Stop() {
    if (!IsValid()) {
        return;
    }
    impl_->stop_after_fade = false;
    ma_sound_stop(&impl_->sound);
    ma_sound_seek_to_pcm_frame(&impl_->sound, 0);
    ma_sound_set_fade_in_milliseconds(&impl_->sound, 1.0f, 1.0f, 0);
}

void AudioSourceComponent::FadeTo(float gain, float duration_seconds) {
    if (!IsValid()) {
        return;
    }
    impl_->stop_after_fade = false;
    ma_sound_set_fade_in_milliseconds(
        &impl_->sound, -1.0f, std::max(0.0f, gain),
        static_cast<ma_uint64>(
            std::max(0.0f, duration_seconds) * 1000.0f));
}

void AudioSourceComponent::FadeOut(
    float duration_seconds, bool stop_after_fade) {
    if (!IsValid()) {
        return;
    }
    const float duration = std::max(0.0f, duration_seconds);
    ma_sound_set_fade_in_milliseconds(
        &impl_->sound, -1.0f, 0.0f,
        static_cast<ma_uint64>(duration * 1000.0f));
    impl_->stop_after_fade = stop_after_fade;
    impl_->fade_stop_time =
        std::chrono::steady_clock::now() +
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<float>(duration));
    if (stop_after_fade && duration <= 0.0f) {
        Pause();
    }
}

void AudioSourceComponent::SetLooping(bool looping) {
    if (IsValid()) {
        impl_->desc.loop = looping;
        ma_sound_set_looping(
            &impl_->sound, looping ? MA_TRUE : MA_FALSE);
    }
}

bool AudioSourceComponent::IsLooping() const {
    return IsValid() && ma_sound_is_looping(&impl_->sound);
}

bool AudioSourceComponent::IsPlaying() const {
    return IsValid() && ma_sound_is_playing(&impl_->sound);
}

bool AudioSourceComponent::IsAtEnd() const {
    return IsValid() && ma_sound_at_end(&impl_->sound);
}

void AudioSourceComponent::SetVolume(float volume) {
    if (IsValid()) {
        impl_->volume = std::max(0.0f, volume);
        ma_sound_set_volume(&impl_->sound, impl_->volume);
    }
}

float AudioSourceComponent::GetVolume() const {
    return impl_ ? impl_->volume : 0.0f;
}

void AudioSourceComponent::SetPitch(float pitch) {
    if (IsValid()) {
        impl_->desc.pitch = std::max(0.01f, pitch);
        ma_sound_set_pitch(&impl_->sound, impl_->desc.pitch);
    }
}

float AudioSourceComponent::GetPitch() const {
    return IsValid() ? ma_sound_get_pitch(&impl_->sound) : 0.0f;
}

void AudioSourceComponent::SetSpatialMode(AudioSpatialMode mode) {
    if (!IsValid()) {
        return;
    }
    impl_->desc.spatial_mode = mode;
    ma_sound_set_spatialization_enabled(
        &impl_->sound,
        mode == AudioSpatialMode::ThreeDimensional ?
            MA_TRUE : MA_FALSE);
}

AudioSpatialMode AudioSourceComponent::GetSpatialMode() const {
    return impl_ ? impl_->desc.spatial_mode :
        AudioSpatialMode::TwoDimensional;
}

void AudioSourceComponent::SetPosition(const glm::vec3& position) {
    if (IsValid()) {
        impl_->desc.position = position;
        ma_sound_set_position(
            &impl_->sound, position.x, position.y, position.z);
    }
}

glm::vec3 AudioSourceComponent::GetPosition() const {
    return impl_ ? impl_->desc.position : glm::vec3(0.0f);
}

void AudioSourceComponent::SetVelocity(const glm::vec3& velocity) {
    if (IsValid()) {
        impl_->desc.velocity = velocity;
        ma_sound_set_velocity(
            &impl_->sound, velocity.x, velocity.y, velocity.z);
    }
}

void AudioSourceComponent::SetDistanceRange(
    float minimum, float maximum) {
    if (!IsValid()) {
        return;
    }
    minimum = std::max(0.0f, minimum);
    maximum = std::max(minimum, maximum);
    impl_->desc.min_distance = minimum;
    impl_->desc.max_distance = maximum;
    ma_sound_set_min_distance(&impl_->sound, minimum);
    ma_sound_set_max_distance(&impl_->sound, maximum);
}

void AudioSourceComponent::SetAttenuationModel(
    AudioAttenuationModel model) {
    if (IsValid()) {
        impl_->desc.attenuation = model;
        ma_sound_set_attenuation_model(
            &impl_->sound, ToMiniaudioAttenuation(model));
    }
}

void AudioSourceComponent::SyncFromTransform(const Transform& transform) {
    SetPosition(transform.GetWorldPosition());
}

float AudioSourceComponent::GetCursorSeconds() const {
    float cursor = 0.0f;
    if (IsValid()) {
        ma_sound_get_cursor_in_seconds(&impl_->sound, &cursor);
    }
    return cursor;
}

float AudioSourceComponent::GetLengthSeconds() const {
    float length = 0.0f;
    if (IsValid()) {
        ma_sound_get_length_in_seconds(&impl_->sound, &length);
    }
    return length;
}

const std::string& AudioSourceComponent::GetPath() const {
    static const std::string empty;
    return impl_ ? impl_->desc.path : empty;
}

const std::string& AudioSourceComponent::GetDebugName() const {
    static const std::string empty;
    return impl_ ? impl_->desc.debug_name : empty;
}

AudioBus AudioSourceComponent::GetBus() const {
    return impl_ ? impl_->desc.bus : AudioBus::Sfx;
}

bool AudioSourceComponent::IsStreaming() const {
    return impl_ && impl_->desc.streaming;
}

void AudioSourceComponent::Update() {
    if (IsValid() && impl_->stop_after_fade &&
        std::chrono::steady_clock::now() >= impl_->fade_stop_time) {
        Pause();
    }
}

void AudioSourceComponent::Invalidate() {
    if (impl_ && impl_->initialized) {
        ma_sound_uninit(&impl_->sound);
        impl_->initialized = false;
    }
}

AudioListenerComponent::AudioListenerComponent(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

AudioListenerComponent::~AudioListenerComponent() {
    Invalidate();
}

bool AudioListenerComponent::IsValid() const {
    return impl_ && impl_->engine;
}

void AudioListenerComponent::SetEnabled(bool enabled) {
    if (IsValid()) {
        impl_->enabled = enabled;
        ma_engine_listener_set_enabled(
            impl_->engine, impl_->index,
            enabled ? MA_TRUE : MA_FALSE);
    }
}

bool AudioListenerComponent::IsEnabled() const {
    return IsValid() && impl_->enabled;
}

void AudioListenerComponent::SetPosition(const glm::vec3& position) {
    if (IsValid()) {
        ma_engine_listener_set_position(
            impl_->engine, impl_->index,
            position.x, position.y, position.z);
    }
}

void AudioListenerComponent::SetVelocity(const glm::vec3& velocity) {
    if (IsValid()) {
        ma_engine_listener_set_velocity(
            impl_->engine, impl_->index,
            velocity.x, velocity.y, velocity.z);
    }
}

void AudioListenerComponent::SetOrientation(
    const glm::vec3& forward, const glm::vec3& up) {
    if (!IsValid()) {
        return;
    }
    const glm::vec3 safe_forward =
        glm::length(forward) > 0.0001f ?
            glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f);
    const glm::vec3 safe_up =
        glm::length(up) > 0.0001f ?
            glm::normalize(up) : glm::vec3(0.0f, 1.0f, 0.0f);
    ma_engine_listener_set_direction(
        impl_->engine, impl_->index,
        safe_forward.x, safe_forward.y, safe_forward.z);
    ma_engine_listener_set_world_up(
        impl_->engine, impl_->index,
        safe_up.x, safe_up.y, safe_up.z);
}

void AudioListenerComponent::SyncFromTransform(
    const Transform& transform) {
    SetPosition(transform.GetWorldPosition());
    const glm::quat rotation = transform.GetWorldRotation();
    SetOrientation(
        rotation * glm::vec3(0.0f, 0.0f, -1.0f),
        rotation * glm::vec3(0.0f, 1.0f, 0.0f));
}

void AudioListenerComponent::Invalidate() {
    if (impl_) {
        impl_->engine = nullptr;
    }
}

AudioSystem::AudioSystem() : impl_(std::make_unique<Impl>()) {}

AudioSystem::~AudioSystem() {
    Shutdown();
}

bool AudioSystem::Initialize(const AudioSystemConfig& config) {
    Shutdown();
    impl_->config = config;
    ma_engine_config engine_config = ma_engine_config_init();
    engine_config.sampleRate = config.sample_rate;
    engine_config.channels = config.channels;
    engine_config.listenerCount =
        std::clamp(config.listener_count, 1u,
                   static_cast<uint32_t>(MA_ENGINE_MAX_LISTENERS));

    const ma_result result =
        ma_engine_init(&engine_config, &impl_->engine);
    if (result != MA_SUCCESS) {
        SPDLOG_ERROR(
            "Failed to initialize audio device: {}",
            ma_result_description(result));
        return false;
    }
    impl_->initialized = true;

    auto initialize_group = [&](ma_sound_group* group,
                                bool* initialized) {
        const ma_result group_result =
            ma_sound_group_init(&impl_->engine, 0, nullptr, group);
        *initialized = group_result == MA_SUCCESS;
        return *initialized;
    };
    if (!initialize_group(
            &impl_->music_group, &impl_->music_group_initialized) ||
        !initialize_group(
            &impl_->sfx_group, &impl_->sfx_group_initialized) ||
        !initialize_group(
            &impl_->ui_group, &impl_->ui_group_initialized)) {
        SPDLOG_ERROR("Failed to initialize audio mixer groups");
        Shutdown();
        return false;
    }

    SetMasterVolume(1.0f);
    SetBusVolume(AudioBus::Music, 1.0f);
    SetBusVolume(AudioBus::Sfx, 1.0f);
    SetBusVolume(AudioBus::UI, 1.0f);
    SPDLOG_INFO("Audio system initialized with miniaudio {}",
                ma_version_string());
    return true;
}

void AudioSystem::Shutdown() {
    if (!impl_) {
        return;
    }
    for (auto& weak_source : impl_->sources) {
        if (auto source = weak_source.lock()) {
            source->Invalidate();
        }
    }
    for (auto& weak_listener : impl_->listeners) {
        if (auto listener = weak_listener.lock()) {
            listener->Invalidate();
        }
    }
    impl_->music.reset();
    impl_->one_shots.clear();
    impl_->sources.clear();
    impl_->listeners.clear();

    if (impl_->ui_group_initialized) {
        ma_sound_group_uninit(&impl_->ui_group);
        impl_->ui_group_initialized = false;
    }
    if (impl_->sfx_group_initialized) {
        ma_sound_group_uninit(&impl_->sfx_group);
        impl_->sfx_group_initialized = false;
    }
    if (impl_->music_group_initialized) {
        ma_sound_group_uninit(&impl_->music_group);
        impl_->music_group_initialized = false;
    }
    if (impl_->initialized) {
        ma_engine_uninit(&impl_->engine);
        impl_->initialized = false;
    }
}

void AudioSystem::Update() {
    if (!IsInitialized()) {
        return;
    }
    for (auto it = impl_->sources.begin(); it != impl_->sources.end();) {
        if (auto source = it->lock()) {
            source->Update();
            ++it;
        } else {
            it = impl_->sources.erase(it);
        }
    }
    std::erase_if(
        impl_->one_shots,
        [](const std::shared_ptr<AudioSourceComponent>& source) {
            return !source || source->IsAtEnd();
        });
}

bool AudioSystem::IsInitialized() const {
    return impl_ && impl_->initialized;
}

std::shared_ptr<AudioSourceComponent> AudioSystem::CreateSource(
    const AudioSourceDesc& desc) {
    if (!IsInitialized() || desc.path.empty()) {
        return nullptr;
    }
    auto source_impl = std::make_unique<AudioSourceComponent::Impl>();
    source_impl->desc = desc;
    source_impl->desc.debug_name = DefaultDebugName(desc);
    source_impl->volume = std::max(0.0f, desc.volume);

    ma_uint32 flags = 0;
    if (desc.streaming) {
        flags |= MA_SOUND_FLAG_STREAM;
    } else {
        flags |= MA_SOUND_FLAG_DECODE;
    }
    if (desc.spatial_mode == AudioSpatialMode::TwoDimensional) {
        flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
    }
    const ma_result result = ma_sound_init_from_file(
        &impl_->engine, desc.path.c_str(), flags,
        impl_->GroupForBus(desc.bus), nullptr, &source_impl->sound);
    if (result != MA_SUCCESS) {
        SPDLOG_ERROR(
            "Failed to load audio '{}': {}",
            desc.path, ma_result_description(result));
        return nullptr;
    }
    source_impl->initialized = true;
    auto source = std::shared_ptr<AudioSourceComponent>(
        new AudioSourceComponent(std::move(source_impl)));
    source->SetVolume(desc.volume);
    source->SetPitch(desc.pitch);
    source->SetLooping(desc.loop);
    source->SetSpatialMode(desc.spatial_mode);
    source->SetPosition(desc.position);
    source->SetVelocity(desc.velocity);
    source->SetDistanceRange(desc.min_distance, desc.max_distance);
    source->SetAttenuationModel(desc.attenuation);
    impl_->sources.push_back(source);
    if (desc.play_on_create && !source->Play()) {
        return nullptr;
    }
    return source;
}

std::shared_ptr<AudioSourceComponent> AudioSystem::PlayOneShot(
    const AudioSourceDesc& desc) {
    AudioSourceDesc one_shot_desc = desc;
    one_shot_desc.loop = false;
    one_shot_desc.play_on_create = true;
    auto source = CreateSource(one_shot_desc);
    if (source) {
        impl_->one_shots.push_back(source);
    }
    return source;
}

std::shared_ptr<AudioSourceComponent> AudioSystem::PlayMusic(
    const std::string& path, bool loop, float fade_in_seconds) {
    StopMusic(0.0f);
    AudioSourceDesc desc;
    desc.path = path;
    desc.debug_name = "BGM";
    desc.bus = AudioBus::Music;
    desc.streaming = true;
    desc.loop = loop;
    auto music = CreateSource(desc);
    if (!music || !music->Play(fade_in_seconds)) {
        return nullptr;
    }
    impl_->music = music;
    return music;
}

void AudioSystem::StopMusic(float fade_out_seconds) {
    if (!impl_->music) {
        return;
    }
    if (fade_out_seconds > 0.0f) {
        impl_->music->FadeOut(fade_out_seconds, true);
    } else {
        impl_->music->Stop();
        impl_->music.reset();
    }
}

std::shared_ptr<AudioListenerComponent> AudioSystem::CreateListener(
    uint32_t listener_index) {
    if (!IsInitialized() ||
        listener_index >= impl_->engine.listenerCount) {
        return nullptr;
    }
    auto listener_impl = std::make_unique<AudioListenerComponent::Impl>();
    listener_impl->engine = &impl_->engine;
    listener_impl->index = listener_index;
    auto listener = std::shared_ptr<AudioListenerComponent>(
        new AudioListenerComponent(std::move(listener_impl)));
    listener->SetEnabled(true);
    listener->SetOrientation(
        glm::vec3(0.0f, 0.0f, -1.0f),
        glm::vec3(0.0f, 1.0f, 0.0f));
    impl_->listeners.push_back(listener);
    return listener;
}

void AudioSystem::SetMasterVolume(float volume) {
    if (!IsInitialized()) {
        return;
    }
    impl_->master_volume = ClampVolume(volume);
    ma_engine_set_volume(&impl_->engine, impl_->master_volume);
}

void AudioSystem::SetBusVolume(AudioBus bus, float volume) {
    if (!IsInitialized()) {
        return;
    }
    const float clamped = ClampVolume(volume);
    ma_sound_group_set_volume(impl_->GroupForBus(bus), clamped);
    switch (bus) {
        case AudioBus::Music:
            impl_->music_volume = clamped;
            break;
        case AudioBus::UI:
            impl_->ui_volume = clamped;
            break;
        case AudioBus::Sfx:
            impl_->sfx_volume = clamped;
            break;
    }
}

float AudioSystem::GetMasterVolume() const {
    return impl_ ? impl_->master_volume : 0.0f;
}

float AudioSystem::GetBusVolume(AudioBus bus) const {
    if (!impl_) {
        return 0.0f;
    }
    switch (bus) {
        case AudioBus::Music:
            return impl_->music_volume;
        case AudioBus::UI:
            return impl_->ui_volume;
        case AudioBus::Sfx:
        default:
            return impl_->sfx_volume;
    }
}

AudioDebugSnapshot AudioSystem::GetDebugSnapshot() const {
    AudioDebugSnapshot snapshot;
    snapshot.initialized = IsInitialized();
    if (!snapshot.initialized) {
        return snapshot;
    }
    const ma_device* device = ma_engine_get_device(&impl_->engine);
    if (device) {
        snapshot.backend_name =
            ma_get_backend_name(device->pContext->backend);
        snapshot.device_name = device->playback.name;
        snapshot.sample_rate = device->sampleRate;
        snapshot.channels = device->playback.channels;
    } else {
        snapshot.sample_rate = impl_->engine.sampleRate;
        snapshot.channels = ma_engine_get_channels(&impl_->engine);
    }
    snapshot.master_volume = impl_->master_volume;
    snapshot.music_volume = impl_->music_volume;
    snapshot.sfx_volume = impl_->sfx_volume;
    snapshot.ui_volume = impl_->ui_volume;
    for (const auto& weak_source : impl_->sources) {
        auto source = weak_source.lock();
        if (!source || !source->IsValid()) {
            continue;
        }
        snapshot.sources.push_back({
            .name = source->GetDebugName(),
            .path = source->GetPath(),
            .bus = source->GetBus(),
            .spatial_mode = source->GetSpatialMode(),
            .streaming = source->IsStreaming(),
            .looping = source->IsLooping(),
            .playing = source->IsPlaying(),
            .volume = source->GetVolume(),
            .cursor_seconds = source->GetCursorSeconds(),
            .length_seconds = source->GetLengthSeconds(),
            .position = source->GetPosition(),
        });
    }
    return snapshot;
}

}  // namespace leisure
