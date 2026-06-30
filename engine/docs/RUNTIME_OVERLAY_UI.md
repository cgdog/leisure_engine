# Runtime Overlay UI

Status: 2026-06-28

`leisure::OverlayUI` is the backend-independent runtime HUD API. It is an
immediate drawing interface: applications keep menu state and hit testing, while
the engine provides drawing primitives, text measurement, and lightweight layout
helpers.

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

- localized ToolUI language switching
- runtime overlay UTF-8 text
- safe area and reserved HUD bands
- wrapping flow layout for resource chips
- fitted text for top-bar labels
- wrapped labels for long localized copy
- world-space labels and progress bars
