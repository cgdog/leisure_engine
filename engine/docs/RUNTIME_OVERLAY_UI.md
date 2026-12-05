# Runtime Overlay UI

Status: 2026-07-04

`leisure::OverlayUI` is the backend-independent runtime HUD API. It is an
engine-owned runtime UI surface with a retained-mode UI tree for interactive
game UI and an immediate drawing compatibility layer for lightweight HUD
primitives, world labels, and debug-style overlays.

## Retained Runtime UI

Use `OverlayUI::Retained()` for runtime UI that owns interaction state, focus,
commands, layout, and dirty rebuilds. The retained context exposes:

- `UiTree` and generational `NodeId` handles for stable create/destroy/find.
- `UiStyle`, `LayoutStyle`, `UiLength`, margins, padding, colors, text style,
  and state flags.
- Absolute, anchor, horizontal stack, vertical stack, single-line flex, and
  basic grid layout.
- `Panel`, `Text`, `Image`, `Button`, `Toggle`, `Slider`, `ProgressBar`,
  `InputField`, `ScrollView`, and virtualized `ListView` MVP widgets.
- Pointer hover/down/up/click, per-`pointer_id` capture/pressed tracking,
  pointer kind/timestamp metadata, keyboard and controller submit/cancel for
  focused widgets, event capture/target/bubble dispatch, focus state, and
  command callbacks.
- Event dispatch and input processing defer queued mutations until a safe
  boundary. `Destroy()` automatically defers while events are being dispatched,
  and advanced callers can use `EnqueueMutation` / `FlushMutations` for the
  same pattern.
- Automatic and explicit focus navigation through `NavigationConfig`,
  `MoveFocus`, `UiNavigationEvent`, Tab, arrow keys, controller/gamepad
  navigation, and Escape/cancel focus clearing.
  World editors can call `UiContext::SetKeyboardArrowsRequireFocus(true)` and
  `ClearFocus()` after a world click. Physical arrows then remain available
  for repeated scene edits. Tab, Shift+Tab and controller navigation can
  re-enter the toolbar. A focused control or active modal keeps its normal
  arrow behavior. Set the option to false when leaving the editor to restore
  automatic focus entry on physical arrows.
- Modal focus and hit-test trapping through `PushModal`, `PopModal`, and
  `GetTopModal`; the top modal constrains pointer hit tests and focus
  navigation to its subtree, and Escape closes it while restoring prior focus.
- `IViewModel` one-way bindings for text, visibility, enabled state, texture,
  opacity, colors, size, position, slider value, and toggle checked state.
- Explicit property tweens for opacity, position, size, and colors with linear,
  out-quad, and out-cubic easing.
- Automatic style transitions for retained background color, text color, and
  opacity when hover, pressed, focused, disabled, inline style, or style-rule
  resolution changes the target style.
- `UiDrawList` generation that the existing overlay renderer converts to the
  same rect/image/text GPU path.
- JSON document loading through `LoadDocument` / `LoadDocumentFromJson`,
  including document-declared bindings, referenced stylesheets, and theme
  tokens. Unknown node, layout, style, and binding object properties are
  recorded as warnings while loading continues.
- Retained clip commands for scrollable content, with renderer-side clipping
  for retained rectangles/images/text command bounds.
- `BuildInspectorSnapshot` and `UiInspector` for debug overlays, tree dumps,
  selected-node layout rects, dirty/state/style snapshots, focus/hover/pressed
  tracking, draw/hit-test/layout stats, navigation links, and ListView
  virtualization ranges.

Example:

```cpp
UiContext& ui = overlay.Retained();
NodeId panel = ui.CreatePanel("MainMenu");
UiStyle panel_style;
panel_style.layout.mode = LayoutMode::Vertical;
panel_style.layout.width = UiLength::Px(420.0f);
panel_style.layout.padding = {32.0f, 32.0f, 32.0f, 32.0f};
panel_style.layout.gap = 16.0f;
panel_style.background_color = {0.02f, 0.025f, 0.03f, 0.86f};
ui.SetStyle(panel, panel_style);
ui.Tree().AddChild(ui.Tree().GetRoot(), panel);

NodeId start = ui.CreateButton("StartButton", "Start Game");
ui.SetCommand(start, "mainMenu.start");
ui.Tree().AddChild(panel, start);

ui.Commands().Register("mainMenu.start", [](const CommandContext&) {
    // Start the game.
});
```

## Documents, Stylesheets, And Themes

Runtime UI documents can reference `.uistyle.json` files through the
`stylesheets` array. Style rules support the MVP selectors from the design
document: type (`Button`), class (`.primary`), name (`#StartButton`), and state
selectors such as `.primary:hover` or `Button:pressed`.

Theme tokens are string values stored on `UiTheme` or declared in document and
stylesheet JSON through `tokens`. Color and font style fields can reference a
token with `$token.name`; changing the theme marks the retained tree style
dirty so the next retained update resolves the new values.

```json
{
  "tokens": {
    "color.primary": "#3a86ffff",
    "color.primary.hover": "#5a9bffff",
    "font.body": "NotoSans-Regular"
  },
  "rules": [
    {
      "selector": ".primary",
      "style": {
        "height": 56,
        "backgroundColor": "$color.primary",
        "fontFamily": "$font.body",
        "pointerEvents": "auto"
      }
    },
    {
      "selector": ".primary:hover",
      "style": {
        "backgroundColor": "$color.primary.hover"
      }
    }
  ]
}
```

Style JSON also supports `pointerEvents: "auto" | "none"`. `none` keeps the
node visible and laid out, but prevents that node's own box from becoming the
hit-test target; descendants can still be hit if their own pointer events are
enabled. This is useful for tooltip, decoration, and translucent overlay
layers that should not steal clicks from lower siblings.

```cpp
UiTheme theme;
theme.tokens["color.primary"] = "#2f6de8ff";
theme.tokens["font.body"] = "NotoSans-Regular";
ui.SetTheme(std::move(theme));

UiStyleSheetLoadResult sheet = ui.LoadStyleSheet("ui/default.uistyle.json");
UiDocumentLoadResult document = ui.LoadDocument("ui/main_menu.ui.json");
```

`UiLimits` carries the retained UI safety budget: 10,000 nodes per document,
tree depth 128, 1 MiB strings, 100,000 draw commands, and 100,000 px layout
extents by default. Document loading enforces node-count, tree-depth, and
string-size limits; layout clamps measured and arranged boxes to the configured
layout extent; retained draw-list building limits drawable rect/image/text/line
commands while preserving clip push/pop commands. Document-limit violations are
recorded as `Error`s while the loader keeps any already-created safe subtree;
oversized strings are truncated to a UTF-8 boundary. Invalid UTF-8 in JSON input
is rejected by the parser or recorded as an `Error` when encountered in a loaded
string; runtime `SetText`, `InputField` text events, and clipboard paste replace
invalid sequences with U+FFFD before storing text in the retained tree. Invalid
style colors and non-finite or out-of-range numeric style values are skipped and
recorded as loader warnings instead of being applied to the retained tree.
`InputField` composition events use the same UTF-8 sanitization path for
pre-edit and commit text.
Tools and tests can lower these values with `SetLimits()` to validate
bad-document handling.

## Retained Layout

Retained layout supports fixed pixels, percentages, `auto`, and
`stretch(weight)` lengths. `LayoutMode::Flex` is a horizontal flex container.
Child `flexBasis` sets the base size on the main axis; a child main-axis
`stretch(weight)` length consumes positive remaining space by weight, and
overflowing content shrinks proportionally from its base sizes. Set
`flexWrap` to place children onto additional rows when the current row would
overflow. `alignItems`, `justifyContent`, padding, and gap follow the same
semantics as horizontal/vertical stack layout; wrapped rows use `gap` between
rows as well as between items.

```json
{
  "type": "Panel",
  "name": "Toolbar",
  "layout": {
    "mode": "Flex",
    "width": 420,
    "height": 48,
    "gap": 8,
    "alignItems": "Stretch",
    "flexWrap": true
  },
  "children": [
    { "type": "Button", "name": "Back", "layout": { "width": 72 } },
    {
      "type": "Panel",
      "name": "SearchBox",
      "layout": {
        "width": "stretch",
        "flexBasis": 120
      }
    }
  ]
}
```

`LayoutMode::Grid` supports row-major child placement with `gridColumns` and
`gridRows` track lists. Tracks accept the same length values as other layout
fields: pixels, percentages, `auto`, and `stretch(weight)`. Missing rows are
created as `auto` rows as needed for the child count. Child layout can override
auto-placement with zero-based `gridColumn` and `gridRow`, and can span tracks
with `gridColumnSpan` and `gridRowSpan`.

```json
{
  "type": "Panel",
  "name": "InventoryGrid",
  "layout": {
    "mode": "Grid",
    "width": 360,
    "height": 180,
    "gap": 8,
    "alignItems": "Stretch",
    "gridColumns": [80, "stretch", "stretch"],
    "gridRows": [48, "stretch"]
  },
  "children": [
    {
      "type": "Panel",
      "name": "FeaturedItem",
      "layout": {
        "gridColumn": 1,
        "gridRow": 0,
        "gridColumnSpan": 2,
        "gridRowSpan": 2
      }
    }
  ]
}
```

Separate row/column gap controls are still a later layout slice.

Sibling hit testing and paint order honor `zIndex`, with later siblings winning
ties. Set it from C++ with `SetZIndex(node, z)` or from JSON with `"zIndex"`.
Hit testing also respects resolved `pointerEvents`, including values applied
through style rules.

Retained `Image` supports `Stretch`, `Contain`, and `Cover` scale modes.
`Stretch` fills the content box. `Contain` preserves aspect ratio and centers
the image inside the content box. `Cover` preserves aspect ratio and crops UVs
to fill the content box. Aspect-preserving modes need an explicit
`sourceSize`, either through `SetImageSourceSize` or JSON:

```json
{
  "type": "Image",
  "name": "Portrait",
  "texture": "ui/portrait.png",
  "scaleMode": "Cover",
  "sourceSize": [128, 64],
  "layout": { "width": 100, "height": 100 }
}
```

## Retained Example Verification

The `retained_runtime_ui` example supports deterministic screenshot capture:

```sh
./build/bin/retained_runtime_ui \
  --screenshot build/screenshots/retained_runtime_ui.bmp
```

Validate the retained layout structure with the example-local checker:

```sh
python3 examples/retained_runtime_ui/validate_screenshot.py \
  --screenshot build/screenshots/retained_runtime_ui.bmp
```

When `LEISURE_BUILD_TESTS=ON`, CTest registers a no-window self-test for the
checker. When `LEISURE_ENABLE_DISPLAY_SMOKE_TESTS=ON`, CTest also registers a
display-enabled test that runs `retained_runtime_ui`, captures a screenshot,
and validates that the dashboard, controls column, and list region are present.

## Binding And Animation

Runtime UI state should live in the game layer or an `IViewModel`, while the UI
tree owns presentation state. Register a view model with `SetViewModel`, then
add one-way bindings through C++ or a JSON document:

```cpp
ui.SetViewModel(&menu_view_model);
ui.AddBinding(BindingDesc{
    .node = gold_label,
    .property = UiProperty::Text,
    .path = "player.gold",
    .format = "Gold: {}",
});
```

```json
{
  "type": "Text",
  "name": "GoldText",
  "bindings": {
    "text": {
      "path": "player.gold",
      "format": "Gold: {}",
      "mode": "OneWay"
    }
  }
}
```

Bindings poll `IViewModel::GetVersion(path)` each retained update and only read
the value when the version changes. One-way `Value` bindings drive `Slider` and
`ProgressBar` values. `TwoWay` bindings are supported for `InputField` text,
`Slider` value, and `Toggle` checked state. The current source update triggers
are `OnChange`, `OnCommit`, and `Explicit`; `Explicit` does not write
automatically yet and is reserved for application-driven commit.

Commands remain the event-to-game bridge. A button command can update game
state or the view model, and the next retained update applies any changed
bindings.

Use explicit tweens for open/close and feedback animation:

```cpp
ui.StartTween(TweenDesc{
    .node = panel,
    .property = AnimProperty::Opacity,
    .from = 0.0,
    .to = 1.0,
    .duration = 0.18f,
    .ease = EaseType::OutCubic,
});
```

Active tweens are advanced from the engine frame delta and automatically stop
when complete or when their target node is destroyed.

Use style transitions for automatic state feedback:

```cpp
ui.SetTransitions(start, {
    UiTransitionDesc{
        .property = UiTransitionProperty::BackgroundColor,
        .duration = 0.14f,
        .ease = EaseType::OutQuad,
    },
});
```

```json
{
  "type": "Button",
  "name": "StartButton",
  "style": {
    "backgroundColor": "#263140",
    "transitions": {
      "backgroundColor": {
        "duration": 0.14,
        "ease": "OutQuad"
      }
    }
  }
}
```

Transitions are started when style resolution changes the target value. The
current transition properties are `backgroundColor`, `textColor`, and
`opacity`; layout properties are intentionally not interpolated by automatic
state transitions yet.

## Scroll Views And Lists

Use `CreateScrollView` for clipped runtime panels with wheel scrolling. Child
layout is arranged relative to the scroll view content rect and offset by
`ScrollViewData::scroll_offset`; the renderer consumes retained clip commands
so children outside the viewport are not submitted as normal visible geometry.

`CreateListView` provides a first virtualized list path for large data sets.
When a list is placed inside a scroll view, it uses the nearest scroll view's
vertical offset and viewport height to calculate `first_visible_index` and
`visible_count`, creates only the visible item pool plus a small buffer, and
reuses those item nodes as scrolling changes. Lists can use a fixed
`itemHeight` or optional per-row heights through `SetListViewItemHeights` /
JSON `itemHeights`:

```cpp
NodeId scroll = ui.CreateScrollView("InventoryScroll");
NodeId list = ui.CreateListView("InventoryRows", item_count, 24.0f);
ui.Tree().AddChild(scroll, list);
ui.SetListViewBindCallback(list, [&](NodeId item, uint32_t index) {
    ui.SetText(item, inventory[index].display_name);
});
```

The current list implementation is single-axis vertical virtualization.
Scroll views draw scrollbars and support mouse-wheel scrolling plus scrollbar
thumb dragging.

## Focus Navigation

Focusable retained widgets can be moved through automatically or with explicit
neighbors:

```cpp
NavigationConfig nav;
nav.mode = NavigationMode::Explicit;
nav.right = details_button;
ui.SetNavigation(inventory_button, nav);
```

Automatic navigation collects visible, enabled, focusable nodes and chooses a
directional candidate by angle and distance. `Tab`/`Shift+Tab` move next and
previous when modifiers are supplied, arrow keys move geometrically, and
`Escape` clears focus. When focus moves to a child inside a `ScrollView`, the
scroll offset is adjusted so the focused child becomes visible.

The in-engine input bridge preserves key press/release modifier masks, so real
`Shift+Tab` navigation works through the same retained UI path as tests.
Controller, gamepad, remote, or platform back-button code can also feed
backend-neutral `UiNavigationEvent`s into `UiInputFrame::navigation_events`.
Directional events call `MoveFocus`; `Submit` dispatches
`NavigationSubmit`, then activates focused buttons/toggles through the normal
click/command path; `Cancel` dispatches `NavigationCancel`, then pops the
active modal or clears focus when unhandled.

## Modals

Use `PushModal(modal_root)` when a retained panel should temporarily own
interaction. While a modal is active, hit testing starts at the top modal root,
focus navigation only sees focusable descendants of that modal, and attempts to
focus nodes outside the modal are ignored. `PopModal()` closes the top modal and
restores the focus that was active when it was pushed when that node is still
alive:

```cpp
NodeId confirm = ui.CreatePanel("ConfirmDialog");
ui.Tree().AddChild(ui.Tree().GetRoot(), confirm);
ui.PushModal(confirm);
```

Pressing `Escape` or sending `NavigationDirection::Cancel` pops the active
modal by default. Applications that need a custom cancel command can register
normal key/navigation event handlers before deciding whether to call
`PopModal`.

## Basic Controls

`Toggle`, `Slider`, and `InputField` now have retained interaction behavior:

- Toggle responds to pointer click and keyboard submit, updates checked state,
  emits click, executes its command, and can write `UiProperty::Checked` back
  through a two-way binding.
- Slider responds to pointer down/drag/up, clamps its value to `[min, max]`,
  paints a track/fill/thumb, and can write `UiProperty::Value` back through
  `OnChange` or `OnCommit` bindings.
- InputField accepts UTF-8 `text_events`, replaces malformed byte sequences
  with U+FFFD, tracks a caret on UTF-8 codepoint boundaries, supports mouse
  placement plus Left/Right/Home/End movement, supports Shift+movement
  selection, replaces or deletes selected text, handles Backspace/Delete at the
  caret, paints focus/selection/caret feedback, supports Ctrl/Super+A/C/X/V
  clipboard shortcuts through backend-neutral clipboard callbacks with an
  in-memory fallback, accepts backend-neutral composition update/commit/cancel
  events with underlined pre-edit preview, and can write
  `UiProperty::Text` back through `OnChange`, Enter, or focus loss.

Text editing is still intentionally compact: platform candidate-window
placement, virtual keyboard integration, password/placeholder modes, and full
complex-text shaping remain future work.

## Inspector And Diagnostics

Use `UiContext::BuildInspectorSnapshot()` when tools or logs need a
backend-neutral view of the retained tree. The snapshot includes tree order,
depth, type/name, layout boxes, dirty flags, state flags, resolved style,
focus/hover/pressed/capture nodes, the last hit-test target, and current
`UiStats`.

`UiInspector` can draw a lightweight debug overlay into any `UiDrawList`:

```cpp
UiInspector inspector;
inspector.Select(start_button);
inspector.DrawOverlay(overlay.Retained(), overlay.RetainedDrawList());
```

The overlay highlights the selected node's border/content rects and draws a
small text panel with tree, state, dirty, focus, hit-test, draw-count, retained
draw-batch estimate, rebuild counts, and event/style/layout/paint/total timing
information, including the active top modal. `UiStats` also records total and
visible node counts so tools can spot invisible tree growth. When a `ListView`
is selected, it also shows item count, first visible index, visible count, pool
size, fixed vs variable row mode, and outlines the currently pooled rows with
their item indices. When a focusable widget is selected, it draws effective
keyboard/controller navigation links to the target widgets; explicit links use a
stronger line than automatic links. It is intended for development diagnostics
rather than shipped game UI.

The engine begins the retained frame before `Application::OnOverlayUI`, then
processes input, updates layout, builds draw commands, and appends them before
the late runtime overlay render pass. Existing immediate drawing calls made in
the same callback remain valid and render together with retained output.

## Layout Helpers

Use layout helpers whenever text can change length because of localization,
DPI, debug settings, or dynamic game state.

- `GetDisplayRect()` returns the full overlay canvas.
- `GetSafeArea(margin)` returns an inset display rect for HUD content.
- `ReserveArea(&available, edge, size, gap)` cuts a top, bottom, left, or right
  band out of an available rect and updates the remaining space. This is the
  preferred way to keep top HUD bars, bottom status panels, side panels, and
  floating annotations from overlapping.
- `AnchorRect(bounds, size, anchor)` places a fixed-size rect within another
  rect.
- `ClampRectToBounds(rect, bounds)` moves or shrinks a rect so it stays inside
  bounds.

## Linear And Flow Layout

`LinearLayout` is for a single row or column when every item should stay on one
axis.

`FlowLayout` is for rows or columns that may wrap. It is useful for resource
chips, status badges, debug counters, and localized UI labels whose width is not
stable across languages.

Both layout functions operate on measured `OverlayLayoutItem::size` values and
write output `UIRect`s. Measure labels, icons, and bars first, then draw into
the returned rects.

```cpp
std::array<OverlayLayoutItem, 3> items;
items[0].size = ui.MeasureLabel(power_text, label_style);
items[1].size = ui.MeasureLabel(ammo_text, label_style);
items[2].size = ui.MeasureLabel(parts_text, label_style);

std::array<UIRect, 3> rects;
OverlayFlowLayoutStyle flow;
flow.gap = Vec2(8.0f, 6.0f);
ui.FlowLayout(resource_area, items, rects, flow);

for (size_t i = 0; i < rects.size(); ++i) {
    ui.Label(rects[i], labels[i], label_style);
}
```

The returned `OverlayLayoutResult` reports `required_size`, `line_count`, and
`overflow`. During UI development, treat `overflow == true` as a layout bug to
fix by reserving more space, reducing text size, wrapping, or removing noisy HUD
content.

## Text Fit And Wrap

`Label(rect, text, style)` automatically reduces the label text size when the
measured text would exceed the padded content rect. This keeps fixed-size chips
and status badges inside their borders across DPI and language changes. Prefer
measuring labels and giving them enough room first; automatic fitting is a
safety net, not a substitute for good layout.

Centered and bottom-anchored text uses the visible glyph bounds rather than only
the font line box. This keeps English and CJK labels visually centered inside
HUD frames. Runtime overlay geometry is snapped to whole pixels before it is
submitted, reducing subpixel shimmer in HUD borders and world-space labels.
Use `MeasureText` when sizing a single visible text run, and
`MeasureLineHeight` when advancing wrapped or multi-line rows.
`Label` and `LabelWrapped` size and fit their text with full line boxes, then
center each visible glyph run within its row so compact HUD chips remain
vertically balanced across fonts and languages.

Use `TextFitted` for short single-line labels that must remain inside a known
width, such as clock text or wave counters.

Use `TextWrapped` or `LabelWrapped` for longer copy. Wrapping prefers ASCII word
breaks and falls back to UTF-8 codepoint boundaries, so Chinese text can wrap
without embedded spaces.

```cpp
ui.TextFitted(
    title_position, title, title_width, title_style,
    UIAnchor::TopCenter, 10.0f);

ui.LabelWrapped(
    message_panel, localized_message, message_style,
    UIAnchor::Center, 2.0f);
```

## Localization And Fonts

Overlay text is UTF-8. Applications should pass localized strings from
`leisure::Localization` and configure a shipped UI font through
`EngineConfig::ui_font_paths` for production builds.

During development the engine attempts to find a system CJK-capable font. If no
usable TrueType/OpenType font is found, the runtime overlay falls back to its
built-in ASCII bitmap font.

Solid-color overlay primitives use a reserved white pixel inside the active
font atlas. This lets common HUD compositions draw panels, outlines, bars, and
text through one texture batch while preserving command order. Explicit
`Image(TextureHandle, ...)` calls still use their own texture and may create a
separate batch.

## Example

`examples/runtime_overlay` demonstrates:

- a retained-mode interactive panel and button command
- localized ToolUI language switching
- runtime overlay UTF-8 text
- safe area and reserved HUD bands
- wrapping flow layout for resource chips
- fitted text for top-bar labels
- wrapped labels for long localized copy
- world-space labels and progress bars
