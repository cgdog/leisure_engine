# Session display suspension

`IWindow::QuerySessionDisplayState()` returns the last received user-session
display state: `On`, `Dimmed`, `Off`, or `std::nullopt` when unknown or unsupported.
It is not a per-monitor state, a window visibility/focus query, a lock-screen
detector, or a power-plan setting. The query has no wake or keep-awake effect.

Windows GLFW windows register `GUID_SESSION_DISPLAY_STATUS` after installing
their lifecycle subclass, independent of tray creation. The cache is updated
on the platform event thread. Session 0, session-query failure and notification
registration failure remain unknown. Matching notifications must contain one
DWORD with value 0/1/2; malformed/unknown payloads clear the cache to unknown.
Other power-setting GUIDs do not change it. Destruction and partial-startup
rollback unregister before destroying the native window; unexpected native
destruction also clears the registration. Other hosts currently inherit the
unknown result.

Applications opt in explicitly:

```cpp
leisure::EngineConfig config;
config.suspend_when_display_off = true; // default is false
```

The engine polls events first. Explicit Off then stops before pending
presentation changes, frame statistics, audio-system Update, simulation,
fence/acquire, command recording, submission and Present. Platform events and
`Application::OnSuspendedTick` continue at the existing 50 ms cadence. On,
Dimmed or unknown release this gate; manual rendering pause, hidden/minimized
windows and zero framebuffer extent remain independent reasons to suspend.
The resume frame does not advance simulation by the display-off duration.
Already submitted work is not cancelled; normal resource/fence ownership and
shutdown idle waits remain in force.

Opted-in gate transitions emit sparse runtime info records in optimized builds,
including `next_frame_fence`, the existing normal-submit attempt sequence.
Successful synchronization creation also emits an opted-in
`sync-sequence-reset` record. These calls respect the runtime logging level
even when compile-time filtering removes general `LOG_INFO` macros. The
sequence increments before queue submission; equal entry/release values with
no intervening reset support no normal submit attempt in that interval, not
driver idleness, successful Presents or completion of already queued work.
Keep the runtime info level enabled for a validation that relies on these
records; missing records mean missing evidence.

`OnSuspendedTick` must stay lightweight. Applications can service host/tray
commands and wall-clock shutdown deadlines there. They must not request GPU
work from this callback. Pausing engine audio-system Update does not itself
stop an audio device's worker thread: products own their desired mixer mute
or pause policy and restore it during normal updates. The runtime-overlay
example demonstrates the opt-in; its render-frame-based screenshot counter
continues after a visible display resumes.

This is an energy-saving policy for invisible presentation, not proof of a
GPU/driver stall fix. Unsupported hosts preserve the old behavior. CPU
payload/policy and source-bound scheduling tests do not substitute for actual
Windows natural off/on and backend-specific resume validation. Do not shorten
OS power timeouts or synthesize system notifications to claim that validation.

Primary API contracts: [display GUIDs](https://learn.microsoft.com/en-us/windows/win32/power/power-setting-guids),
[registration](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-registerpowersettingnotification),
[notification payload](https://learn.microsoft.com/en-us/windows/win32/power/pbt-powersettingchange).
