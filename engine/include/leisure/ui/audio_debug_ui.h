#pragma once

namespace leisure {

class AudioSystem;
class ToolUI;

/** Draws audio device, mixer, and live-source diagnostics in ToolUI. */
void DrawAudioDebugUI(ToolUI& ui, AudioSystem& audio_system);

}  // namespace leisure
