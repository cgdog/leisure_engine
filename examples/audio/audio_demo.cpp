#include "../example_paths.h"

#include <leisure/audio/audio_system.h>
#include <leisure/core/engine.h>
#include <leisure/ui/audio_debug_ui.h>
#include <leisure/ui/tool_ui.h>

#include <string>

using namespace leisure;

int main(int argc, char* argv[]) {
    EngineConfig config;
    config.window_title = "Leisure Engine - Audio";
    config.window_width = 1050;
    config.window_height = 680;
    config.enable_tool_ui = true;
    config.enable_audio = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }
    AudioSystem* audio = engine.GetAudioSystem();
    const std::string bgm_path =
        leisure::examples::AssetPath(argv[0], "audio", "bgm.ogg");
    const std::string sfx_path =
        leisure::examples::AssetPath(argv[0], "audio", "sfx.wav");
    const std::string ui_path =
        leisure::examples::AssetPath(argv[0], "audio", "ui.mp3");

    AudioListenerHandle listener = audio->CreateListener();
    if (!listener.IsValid()) {
        return -1;
    }

    AudioSourceDesc spatial_desc;
    spatial_desc.path = sfx_path;
    spatial_desc.debug_name = "Moving 3D Source";
    spatial_desc.bus = AudioBus::Sfx;
    spatial_desc.spatial_mode = AudioSpatialMode::ThreeDimensional;
    spatial_desc.loop = true;
    spatial_desc.min_distance = 1.0f;
    spatial_desc.max_distance = 12.0f;
    AudioSourceHandle spatial_source = audio->CreateSource(spatial_desc);
    if (!spatial_source.IsValid()) {
        return -1;
    }
    AudioSourceDesc mp3_probe_desc;
    mp3_probe_desc.path = ui_path;
    mp3_probe_desc.debug_name = "MP3 Decode Probe";
    mp3_probe_desc.bus = AudioBus::UI;
    const AudioSourceHandle mp3_probe =
        audio->CreateSource(mp3_probe_desc);
    if (!mp3_probe.IsValid()) {
        return -1;
    }
    audio->DestroySource(mp3_probe);

    AudioSourceHandle bgm =
        audio->PlayMusic(bgm_path, true, 1.0f);
    if (!bgm.IsValid()) {
        return -1;
    }
    float source_x = 3.0f;
    float listener_x = 0.0f;
    bool spatial_loop = true;
    std::string status = "OGG BGM streaming";

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(440.0f, 430.0f);
        ui.SetNextWindowPosition(20.0f, 20.0f);
        if (ui.BeginWindow("Audio Demo")) {
            ui.Text("WAV / OGG / MP3 through the engine audio API");
            ui.Separator();
            if (ui.Button("Play OGG BGM (stream + fade in)")) {
                bgm = audio->PlayMusic(bgm_path, true, 1.5f);
                status = bgm.IsValid() ? "Streaming OGG BGM" : "BGM failed";
            }
            if (ui.Button("Pause BGM") && bgm.IsValid()) {
                if (AudioSourceComponent* source = audio->GetSource(bgm)) {
                    source->Pause();
                    status = "BGM paused";
                }
            }
            if (ui.Button("Resume BGM") && bgm.IsValid()) {
                if (AudioSourceComponent* source = audio->GetSource(bgm)) {
                    source->Play(0.3f);
                    status = "BGM resumed";
                }
            }
            if (ui.Button("Fade out BGM")) {
                audio->StopMusic(1.5f);
                bgm = {};
                status = "BGM fading out";
            }

            ui.Separator();
            if (ui.Button("Play WAV SFX one-shot")) {
                AudioSourceDesc desc;
                desc.path = sfx_path;
                desc.debug_name = "WAV One Shot";
                desc.bus = AudioBus::Sfx;
                status = audio->PlayOneShot(desc).IsValid() ?
                    "Played WAV SFX" : "WAV failed";
            }
            if (ui.Button("Play MP3 UI one-shot")) {
                AudioSourceDesc desc;
                desc.path = ui_path;
                desc.debug_name = "MP3 UI";
                desc.bus = AudioBus::UI;
                status = audio->PlayOneShot(desc).IsValid() ?
                    "Played MP3 UI sound" : "MP3 failed";
            }

            ui.Separator();
            ui.Checkbox("Loop 3D source", &spatial_loop);
            AudioSourceComponent* spatial =
                audio->GetSource(spatial_source);
            AudioListenerComponent* active_listener =
                audio->GetListener(listener);
            if (spatial) {
                spatial->SetLooping(spatial_loop);
            }
            if (ui.Button("Play / resume 3D source")) {
                if (spatial) {
                    spatial->Play(0.25f);
                }
            }
            if (ui.Button("Fade out 3D source")) {
                if (spatial) {
                    spatial->FadeOut(1.0f);
                }
            }
            ui.SliderFloat("3D source X", &source_x, -8.0f, 8.0f);
            ui.SliderFloat("Listener X", &listener_x, -4.0f, 4.0f);
            if (spatial) {
                spatial->SetPosition(Vec3(source_x, 0.0f, -3.0f));
            }
            if (active_listener) {
                active_listener->SetPosition(Vec3(listener_x, 0.0f, 0.0f));
                active_listener->SetOrientation(
                    Vec3(0.0f, 0.0f, -1.0f),
                    Vec3(0.0f, 1.0f, 0.0f));
            }

            ui.Separator();
            ui.Text(status);
        }
        ui.EndWindow();
        DrawAudioDebugUI(ui, *audio);
    });

    engine.Run();
    audio->DestroySource(spatial_source);
    audio->DestroySource(bgm);
    audio->DestroyListener(listener);
    return 0;
}
