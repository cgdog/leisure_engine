# Tool UI and runtime overlays

[Leisure Engine](../Readme.md) · [Choosing a UI layer](#choosing-a-ui-layer) · [Tool windows](#tool-windows) · [Immediate HUD drawing](#immediate-hud-drawing) · [Interactive runtime UI](#interactive-runtime-ui) · [Fonts and text input](#fonts-and-text-input)

## Choosing a UI layer

Leisure Engine has two user-facing UI layers:

- `ToolUI` is for development tools, debug windows, sliders, checkboxes, and
  performance/audio/debug panels.
- `OverlayUI` is a lightweight runtime HUD canvas rendered after the scene or
  post-processing chain and before Tool UI. Use immediate drawing for
  simple HUD elements and `OverlayUI::Retained()` for interactive widgets.

## Tool windows

Applications use the backend-independent `leisure::ToolUI` interface for tool
widgets. Enable it in `EngineConfig` and build widgets in the tool UI callback:

```cpp
#include <leisure/core/engine.h>
#include <leisure/ui/tool_ui.h>

leisure::EngineConfig config;
config.enable_tool_ui = true;

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) return 1;

leisure::ApplicationCallbacks application;
application.on_tool_ui = [](leisure::ToolUI& ui) {
    ui.SetNextWindowSize(320.0f, 0.0f);
    if (ui.BeginWindow("Tools")) {
        ui.Text("Leisure Engine");
    }
    ui.EndWindow();
};
engine.Run(application);
```

`ToolUI` currently provides windows, text, separators, checkboxes, buttons, integer/float/angle sliders, color editors, combo boxes, and keyboard/mouse capture queries. The engine owns UI initialization, per-frame setup, command recording, swapchain handling, and shutdown.

For ordered keyboard input, `InputSystem::GetKeyTransitions()` returns this
frame's raw press/release transitions with per-event modifiers. Retained UI
uses these to preserve multiple taps and focus changes within a slow frame.
Repeats and duplicate edges are ignored. Copy the view before dispatching
callbacks that can feed more input. Polling remains available for actions.

Input capture suppresses and cancels gameplay action state without clearing the
raw keyboard/mouse stream used by runtime UI. Edges and modifiers remain
available when capture changes after platform polling, so the first button
release still reaches retained UI. Releasing capture does not replay held
gameplay input; applications polling raw devices must respect capture themselves.

Scene editors can call `UiContext::SetKeyboardArrowsRequireFocus(true)` and
`ClearFocus()` on a world click. Arrow keys then keep moving the selection
while Tab or a controller can put focus back on the toolbar.

Retained input fields use the native plain-text clipboard through public
`IWindow::GetClipboardText` / `SetClipboardText` UTF-8 operations. Engine connects
the callbacks at overlay initialization; an empty or unavailable clipboard does
not erase selected text. Embedded hosts may supply their own clipboard support.

Windows tray icons default to hiding on title-bar close. Set
`TrayIconConfig::hide_window_on_close = false` to route the request through the
normal close callback even while the icon is visible; applications can finish
saving, reject closure on failure, or accept shutdown.

Window size/position and display dimensions are also exposed through
backend-independent methods so reusable overlays do not depend on Dear ImGui
types.

## Immediate HUD drawing

Applications use `leisure::OverlayUI` for game HUD rendering:

```cpp
#include <leisure/core/engine.h>
#include <leisure/ui/overlay_ui.h>

leisure::EngineConfig config;
config.enable_overlay_ui = true;

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) return 1;

leisure::ApplicationCallbacks application;
application.on_overlay_ui =
    [](leisure::OverlayUI& ui,
       const leisure::RenderFrameData& frame_data) {
         leisure::OverlayPanelStyle panel;
         panel.radius = 8.0f;
         ui.Panel({{24.0f, 24.0f}, {320.0f, 92.0f}}, panel);
         ui.Label({40.0f, 42.0f}, "POWER 84");
         ui.ProgressBar({{40.0f, 70.0f}, {280.0f, 84.0f}}, 0.68f);
    };
engine.Run(application);
```

Runtime overlay size is controlled per draw call through rectangles, text
style sizes, label padding, progress-bar dimensions, line thickness, and
radius values. `OverlayUI::GetDisplaySize()` and `OverlayUI::GetDPIScale()` are
available for application-level layout decisions; `GetDPIScale()` is derived
from the framebuffer/content ratio for HiDPI text measurement and drawing.
There is not yet a single global runtime HUD scale setting.

The runtime overlay batches solid-color primitives and text through the active
font atlas when possible; `Image(TextureHandle, ...)` remains a separate
texture batch.

For rows and columns, use `MeasureLabel`, `MeasureLinearLayout`, and
`LinearLayout` with `OverlayLinearLayoutStyle`. The layout helper supports
horizontal or vertical direction, container padding, item gaps, and
Start/Center/End/Stretch cross-axis alignment.

## Interactive runtime UI

Use `UiContext` through `OverlayUI::Retained()` to keep a widget tree across
frames. Create nodes once and update their properties as game state changes.
The context handles layout, hit testing, focus, modal navigation, scroll views
and text input. Layout and pointer coordinates use logical pixels. The overlay
renderer scales the resulting commands to framebuffer pixels.

See `examples/retained_runtime_ui` for interactive controls and
`examples/runtime_overlay` for immediate drawing. The retained implementation
is organized by responsibility under `engine/src/ui/retained/`.

## Fonts and text input

For shipped multilingual UI, bundle a font under its redistribution license and
set `EngineConfig::ui_font_paths` to UTF-8 **physical** paths. Resolve the font
from `RuntimePaths::GameResourceRoot()` and convert `path.u8string()` to UTF-8
bytes; this setting does not resolve `game://` URIs. Configured paths precede
platform defaults. Both UI loaders preserve Unicode installation directories:
OverlayUI reads a native filesystem path, while ToolUI passes UTF-8 to ImGui's
native Windows file wrapper. Diagnostics also retain UTF-8. Missing fonts keep
the existing platform/default-font fallback; products requiring CJK should
validate their bundled font and audit the loaded path, rather than rely on an
operating-system font being installed or licensed for redistribution. Runtime
OverlayUI retains its one-time loaded-font and fallback diagnostics in Release;
these still obey the severity configured through `SetLogLevel`. ToolUI messages
follow the ordinary compile-time logging policy.

On Windows, Runtime OverlayUI shapes Thai with DirectWrite when a configured
face contains the text. Font measurement and drawing share the resulting glyph
positions. Wrapped labels prefer Thai word boundaries, and retained input
uses the same UTF-8 clusters for caret positions, selection, and deletion.

Dear ImGui, GLFW integration, and Vulkan rendering are private implementation details under `engine/src/ui/`. Examples and engine users should not include `<imgui.h>` or use `ImGui::*`. Replacing the tool UI library should only require another internal `ToolUIBackend` implementation.

Slang compiler and reflection APIs are also implementation details. Slang
headers are included only by engine `.cpp` files; public rendering APIs expose
engine-owned shader layouts, descriptors, and handles.
