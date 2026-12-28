#include "leisure/ui/audio_debug_ui.h"

#include "leisure/audio/audio_system.h"
#include "leisure/ui/tool_ui.h"

#include <algorithm>

namespace leisure {
namespace {

const char* BusName(AudioBus bus) {
    switch (bus) {
        case AudioBus::Music:
            return "Music";
        case AudioBus::UI:
            return "UI";
        case AudioBus::Sfx:
        default:
            return "SFX";
    }
}

void DrawAudioDebugInfo(ToolUI& ui, const AudioDebugSnapshot& snapshot) {
    ui.TextFormat(
        "Backend: %s", snapshot.backend_name.c_str());
    ui.TextFormat(
        "Device: %s", snapshot.device_name.c_str());
    ui.TextFormat(
        "Mix: %u Hz / %u channels",
        snapshot.sample_rate, snapshot.channels);
}

void DrawAudioVolumeControls(ToolUI& ui, const AudioDebugSnapshot& snapshot,
                             AudioSystem& audio_system) {
    float master = snapshot.master_volume;
    float music = snapshot.music_volume;
    float sfx = snapshot.sfx_volume;
    float ui_volume = snapshot.ui_volume;
    if (ui.SliderFloat("Master", &master, 0.0f, 1.0f)) {
        audio_system.SetMasterVolume(master);
    }
    if (ui.SliderFloat("Music", &music, 0.0f, 1.0f)) {
        audio_system.SetBusVolume(AudioBus::Music, music);
    }
    if (ui.SliderFloat("SFX", &sfx, 0.0f, 1.0f)) {
        audio_system.SetBusVolume(AudioBus::Sfx, sfx);
    }
    if (ui.SliderFloat("UI", &ui_volume, 0.0f, 1.0f)) {
        audio_system.SetBusVolume(AudioBus::UI, ui_volume);
    }
}

void DrawActiveAudioSources(ToolUI& ui, const AudioDebugSnapshot& snapshot) {
    ui.TextFormat(
        "Active sources: %zu", snapshot.sources.size());
    for (const AudioSourceDebugInfo& source : snapshot.sources) {
        if (source.length_seconds > 0.0f) {
            ui.TextFormat(
                "%s [%s, %s] %s %.2f / %.2f s",
                source.name.c_str(), BusName(source.bus),
                source.streaming ? "stream" : "decoded",
                source.playing ? "playing" : "stopped",
                source.cursor_seconds, source.length_seconds);
        } else {
            ui.TextFormat(
                "%s [%s, %s] %s %.2f s",
                source.name.c_str(), BusName(source.bus),
                source.streaming ? "stream" : "decoded",
                source.playing ? "playing" : "stopped",
                source.cursor_seconds);
        }
    }
}

}  // namespace

void DrawAudioDebugUI(ToolUI& ui, AudioSystem& audio_system) {
    AudioDebugSnapshot snapshot = audio_system.GetDebugSnapshot();
    ui.SetNextWindowSize(430.0f, 420.0f);
    ui.SetNextWindowPosition(
        std::max(20.0f, ui.GetDisplayWidth() - 450.0f), 20.0f);
    if (ui.BeginWindow("Audio Debug")) {
        if (!snapshot.initialized) {
            ui.Text("Audio system is not initialized.");
            ui.EndWindow();
            return;
        }
        DrawAudioDebugInfo(ui, snapshot);
        ui.Separator();
        DrawAudioVolumeControls(ui, snapshot, audio_system);
        ui.Separator();
        DrawActiveAudioSources(ui, snapshot);
    }
    ui.EndWindow();
}

}  // namespace leisure
