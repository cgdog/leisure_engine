#include "leisure/audio/audio_system.h"
#include "leisure/core/resource_locator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <utility>
#include <vector>

#include <miniaudio.h>
#include <leisure/core/logger.h>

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
    const auto separator = desc.path.find_last_of("/\\");
    return separator == std::string::npos
        ? desc.path : desc.path.substr(separator + 1);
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
    template <typename T>
    struct Slot {
        std::unique_ptr<T> component;
        uint32_t generation = 0;
    };

    ma_engine engine{};
    bool initialized = false;
    ma_sound_group music_group{};
    ma_sound_group sfx_group{};
    ma_sound_group ui_group{};
    bool music_group_initialized = false;
    bool sfx_group_initialized = false;
    bool ui_group_initialized = false;
    AudioSystemConfig config;
    const ResourceLocator* resource_locator = nullptr;
    float master_volume = 1.0f;
    float music_volume = 1.0f;
    float sfx_volume = 1.0f;
    float ui_volume = 1.0f;
    std::vector<Slot<AudioSourceComponent>> sources;
    std::vector<uint32_t> free_source_slots;
    std::vector<AudioSourceHandle> one_shots;
    AudioSourceHandle music;
    std::vector<Slot<AudioListenerComponent>> listeners;
    std::vector<uint32_t> free_listener_slots;
    uint32_t next_generation = 1;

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

    uint32_t AllocateGeneration() {
        const uint32_t generation = next_generation++;
        if (next_generation == 0) {
            next_generation = 1;
        }
        return generation == 0 ? AllocateGeneration() : generation;
    }

    bool InitializeSourceSound(AudioSourceComponent::Impl& source_impl,
                               const AudioSourceDesc& desc,
                               const ResourceLocation& location) {
        ma_uint32 flags = 0;
        if (desc.streaming) {
            flags |= MA_SOUND_FLAG_STREAM;
        } else {
            flags |= MA_SOUND_FLAG_DECODE;
        }
        if (desc.spatial_mode == AudioSpatialMode::TwoDimensional) {
            flags |= MA_SOUND_FLAG_NO_SPATIALIZATION;
        }
    #if defined(_WIN32)
        // The mounted root may contain characters outside the active ANSI code
        // page. Pass the native UTF-16 path directly to miniaudio's Windows API.
        const ma_result result = ma_sound_init_from_file_w(
            &engine, location.physical_path.c_str(), flags,
            GroupForBus(desc.bus), nullptr, &source_impl.sound);
    #else
        const ma_result result = ma_sound_init_from_file(
            &engine, location.physical_path.c_str(), flags,
            GroupForBus(desc.bus), nullptr, &source_impl.sound);
    #endif
        if (result != MA_SUCCESS) {
            LOG_ERROR(
                "Failed to load audio '{}': {}",
                ResourceLocator::Describe(location),
                ma_result_description(result));
            return false;
        }
        source_impl.initialized = true;
        return true;
    }

    bool ApplySourceDesc(AudioSourceComponent& source,
                         const AudioSourceDesc& desc) {
        source.SetVolume(desc.volume);
        source.SetPitch(desc.pitch);
        source.SetLooping(desc.loop);
        source.SetSpatialMode(desc.spatial_mode);
        source.SetPosition(desc.position);
        source.SetVelocity(desc.velocity);
        source.SetDistanceRange(desc.min_distance, desc.max_distance);
        source.SetAttenuationModel(desc.attenuation);
        return !desc.play_on_create || source.Play();
    }

    AudioSourceHandle RegisterSource(
        std::unique_ptr<AudioSourceComponent> source) {
        AudioSourceHandle handle;
        if (!free_source_slots.empty()) {
            handle.id.index = free_source_slots.back();
            free_source_slots.pop_back();
            auto& slot = sources[handle.id.index];
            slot.component = std::move(source);
            slot.generation = AllocateGeneration();
            handle.id.generation = slot.generation;
        } else {
            handle.id.index = static_cast<uint32_t>(sources.size());
            handle.id.generation = AllocateGeneration();
            sources.push_back({
                .component = std::move(source),
                .generation = handle.id.generation,
            });
        }
        return handle;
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

void AudioSourceComponent::SetPosition(const Vec3& position) {
    if (IsValid()) {
        impl_->desc.position = position;
        ma_sound_set_position(
            &impl_->sound, position.x, position.y, position.z);
    }
}

Vec3 AudioSourceComponent::GetPosition() const {
    return impl_ ? impl_->desc.position : Vec3(0.0f);
}

void AudioSourceComponent::SetVelocity(const Vec3& velocity) {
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

void AudioListenerComponent::SetPosition(const Vec3& position) {
    if (IsValid()) {
        ma_engine_listener_set_position(
            impl_->engine, impl_->index,
            position.x, position.y, position.z);
    }
}

void AudioListenerComponent::SetVelocity(const Vec3& velocity) {
    if (IsValid()) {
        ma_engine_listener_set_velocity(
            impl_->engine, impl_->index,
            velocity.x, velocity.y, velocity.z);
    }
}

void AudioListenerComponent::SetOrientation(
    const Vec3& forward, const Vec3& up) {
    if (!IsValid()) {
        return;
    }
    const Vec3 safe_forward =
        Length(forward) > 0.0001f ?
            Normalize(forward) : Vec3(0.0f, 0.0f, -1.0f);
    const Vec3 safe_up =
        Length(up) > 0.0001f ?
            Normalize(up) : Vec3(0.0f, 1.0f, 0.0f);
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
    const Quat rotation = transform.GetWorldRotation();
    SetOrientation(
        rotation * Vec3(0.0f, 0.0f, -1.0f),
        rotation * Vec3(0.0f, 1.0f, 0.0f));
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

bool AudioSystem::Initialize(
    const AudioSystemConfig& config,
    const ResourceLocator& resource_locator) {
    Shutdown();
    impl_->config = config;
    impl_->resource_locator = &resource_locator;
    ma_engine_config engine_config = ma_engine_config_init();
    engine_config.sampleRate = config.sample_rate;
    engine_config.channels = config.channels;
    engine_config.listenerCount =
        std::clamp(config.listener_count, 1u,
                   static_cast<uint32_t>(MA_ENGINE_MAX_LISTENERS));

    const ma_result result =
        ma_engine_init(&engine_config, &impl_->engine);
    if (result != MA_SUCCESS) {
        LOG_ERROR(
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
        LOG_ERROR("Failed to initialize audio mixer groups");
        Shutdown();
        return false;
    }

    SetMasterVolume(1.0f);
    SetBusVolume(AudioBus::Music, 1.0f);
    SetBusVolume(AudioBus::Sfx, 1.0f);
    SetBusVolume(AudioBus::UI, 1.0f);
    LOG_INFO("Audio system initialized with miniaudio {}",
                ma_version_string());
    return true;
}

void AudioSystem::Shutdown() {
    if (!impl_) {
        return;
    }
    for (auto& slot : impl_->sources) {
        if (slot.component) {
            slot.component->Invalidate();
        }
    }
    for (auto& slot : impl_->listeners) {
        if (slot.component) {
            slot.component->Invalidate();
        }
    }
    impl_->music = {};
    impl_->one_shots.clear();
    impl_->sources.clear();
    impl_->free_source_slots.clear();
    impl_->listeners.clear();
    impl_->free_listener_slots.clear();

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
    for (auto& slot : impl_->sources) {
        if (slot.component) {
            slot.component->Update();
        }
    }
    for (auto it = impl_->one_shots.begin();
         it != impl_->one_shots.end();) {
        AudioSourceComponent* source = GetSource(*it);
        if (!source || source->IsAtEnd() || !source->IsPlaying()) {
            const AudioSourceHandle handle = *it;
            it = impl_->one_shots.erase(it);
            DestroySource(handle);
        } else {
            ++it;
        }
    }
}

bool AudioSystem::IsInitialized() const {
    return impl_ && impl_->initialized;
}

AudioSourceComponent* AudioSystem::GetSource(AudioSourceHandle handle) {
    return const_cast<AudioSourceComponent*>(
        std::as_const(*this).GetSource(handle));
}

const AudioSourceComponent* AudioSystem::GetSource(
    AudioSourceHandle handle) const {
    if (!impl_ || !handle.IsValid() ||
        handle.id.index >= impl_->sources.size()) {
        return nullptr;
    }
    const auto& slot = impl_->sources[handle.id.index];
    if (slot.generation != handle.id.generation) {
        return nullptr;
    }
    return slot.component.get();
}

void AudioSystem::DestroySource(AudioSourceHandle handle) {
    if (!impl_ || !handle.IsValid() ||
        handle.id.index >= impl_->sources.size()) {
        return;
    }
    auto& slot = impl_->sources[handle.id.index];
    if (slot.generation != handle.id.generation || !slot.component) {
        return;
    }

    slot.component->Invalidate();
    slot.component.reset();
    slot.generation = impl_->AllocateGeneration();
    impl_->free_source_slots.push_back(handle.id.index);

    std::erase(impl_->one_shots, handle);
    if (impl_->music == handle) {
        impl_->music = {};
    }
}

AudioSourceHandle AudioSystem::CreateSource(const AudioSourceDesc& desc) {
    if (!IsInitialized() || !impl_->resource_locator || desc.path.empty()) {
        return {};
    }
    const ResourceLocation location =
        impl_->resource_locator->Resolve(desc.path);
    if (!location.IsValid()) {
        LOG_ERROR("Unable to resolve audio resource: {}",
                  ResourceLocator::Describe(location));
        return {};
    }
    auto source_impl = std::make_unique<AudioSourceComponent::Impl>();
    source_impl->desc = desc;
    source_impl->desc.debug_name = DefaultDebugName(desc);
    source_impl->volume = std::max(0.0f, desc.volume);
    if (!impl_->InitializeSourceSound(*source_impl, desc, location)) {
        return {};
    }
    std::unique_ptr<AudioSourceComponent> source(
        new AudioSourceComponent(std::move(source_impl)));
    if (!impl_->ApplySourceDesc(*source, desc)) {
        return {};
    }
    return impl_->RegisterSource(std::move(source));
}

AudioSourceHandle AudioSystem::PlayOneShot(const AudioSourceDesc& desc) {
    AudioSourceDesc one_shot_desc = desc;
    one_shot_desc.loop = false;
    one_shot_desc.play_on_create = true;
    const AudioSourceHandle source = CreateSource(one_shot_desc);
    if (source.IsValid()) {
        impl_->one_shots.push_back(source);
    }
    return source;
}

AudioSourceHandle AudioSystem::PlayMusic(
    const std::string& path, bool loop, float fade_in_seconds) {
    StopMusic(0.0f);
    AudioSourceDesc desc;
    desc.path = path;
    desc.debug_name = "BGM";
    desc.bus = AudioBus::Music;
    desc.streaming = true;
    desc.loop = loop;
    const AudioSourceHandle music = CreateSource(desc);
    AudioSourceComponent* source = GetSource(music);
    if (!source || !source->Play(fade_in_seconds)) {
        DestroySource(music);
        return {};
    }
    impl_->music = music;
    return music;
}

void AudioSystem::StopMusic(float fade_out_seconds) {
    AudioSourceComponent* music = GetSource(impl_->music);
    if (!music) {
        impl_->music = {};
        return;
    }
    if (fade_out_seconds > 0.0f) {
        music->FadeOut(fade_out_seconds, true);
        if (std::find(
                impl_->one_shots.begin(), impl_->one_shots.end(),
                impl_->music) == impl_->one_shots.end()) {
            impl_->one_shots.push_back(impl_->music);
        }
        impl_->music = {};
    } else {
        music->Stop();
        DestroySource(impl_->music);
    }
}

AudioListenerComponent* AudioSystem::GetListener(
    AudioListenerHandle handle) {
    return const_cast<AudioListenerComponent*>(
        std::as_const(*this).GetListener(handle));
}

const AudioListenerComponent* AudioSystem::GetListener(
    AudioListenerHandle handle) const {
    if (!impl_ || !handle.IsValid() ||
        handle.id.index >= impl_->listeners.size()) {
        return nullptr;
    }
    const auto& slot = impl_->listeners[handle.id.index];
    if (slot.generation != handle.id.generation) {
        return nullptr;
    }
    return slot.component.get();
}

void AudioSystem::DestroyListener(AudioListenerHandle handle) {
    if (!impl_ || !handle.IsValid() ||
        handle.id.index >= impl_->listeners.size()) {
        return;
    }
    auto& slot = impl_->listeners[handle.id.index];
    if (slot.generation != handle.id.generation || !slot.component) {
        return;
    }
    slot.component->Invalidate();
    slot.component.reset();
    slot.generation = impl_->AllocateGeneration();
    impl_->free_listener_slots.push_back(handle.id.index);
}

AudioListenerHandle AudioSystem::CreateListener(uint32_t listener_index) {
    if (!IsInitialized() ||
        listener_index >= impl_->engine.listenerCount) {
        return {};
    }
    auto listener_impl = std::make_unique<AudioListenerComponent::Impl>();
    listener_impl->engine = &impl_->engine;
    listener_impl->index = listener_index;
    std::unique_ptr<AudioListenerComponent> listener(
        new AudioListenerComponent(std::move(listener_impl)));
    listener->SetEnabled(true);
    listener->SetOrientation(
        Vec3(0.0f, 0.0f, -1.0f),
        Vec3(0.0f, 1.0f, 0.0f));

    AudioListenerHandle handle;
    if (!impl_->free_listener_slots.empty()) {
        handle.id.index = impl_->free_listener_slots.back();
        impl_->free_listener_slots.pop_back();
        auto& slot = impl_->listeners[handle.id.index];
        slot.component = std::move(listener);
        slot.generation = impl_->AllocateGeneration();
        handle.id.generation = slot.generation;
    } else {
        handle.id.index = static_cast<uint32_t>(impl_->listeners.size());
        handle.id.generation = impl_->AllocateGeneration();
        impl_->listeners.push_back({
            .component = std::move(listener),
            .generation = handle.id.generation,
        });
    }
    return handle;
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
    for (const auto& slot : impl_->sources) {
        const AudioSourceComponent* source = slot.component.get();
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
