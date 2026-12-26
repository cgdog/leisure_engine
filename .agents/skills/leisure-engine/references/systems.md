# Engine systems

## Browser runtime

- WebGPU ToolUI uses ImGui's GLFW and WGPU integrations and a private RHI bridge. The Web build can preload a CJK-capable TTF using `LEISURE_WEB_FONT_FILE`. Native system fonts are unavailable there.
- Current Emscripten targets are single-threaded. Jolt runs locally, render worker requests use serial fallback, and async saves return a ready future. MEMFS saves last for the current page. Web Audio may require user interaction before playback.

## Animation

- `PropertyAnimator` provides callback-backed keyframes for arbitrary properties.
- `SkeletalAnimator` evaluates glTF node channels/clips and skin matrices. `SetPlaybackRange` isolates a subclip, and `SetLoopBlendDuration` can ease its final pose into the opposite playback boundary before a forward or reverse wrap; duration `0` preserves exact authored sampling. Persistent node pose modifiers can multiply scale or adjust authored translation/rotation amplitude around the rest pose; translation amplitude `0` removes root motion while preserving descendant animation. `GPUSkinningPalette` uploads per-frame joint matrices and binds them to materials.
- Follow `examples/animation_demo` for CPU animation, clip control, skeletal evaluation, and GPU skinning.
- Detach palette bindings before replacing a skinned visual. `GPUSkinningPalette::Cleanup` retires per-slot buffers through the renderer, which keeps the backing storage alive for submitted draws.

## Physics

- Gaussian assets contain no collision surface. Both `gaussian_splatting_synthetic` and `gaussian_splatting_bonsai` support `--walk` through their shared viewer. The viewer supplies authored Jolt floor and table proxies plus a capsule character independently of the visual data.

- Backend-independent `PhysicsWorld` supports rigid bodies, shapes, layers, transforms, forces/impulses, queries, stepping, and scene synchronization.
- `PhysicsCharacterController` provides capsule character movement/grounding. Jolt 5.5.0 implementation stays private under `engine/src/physics/backend/jolt/`.
- Follow both programs in `examples/physics`.

## Audio

- `AudioSystem` supports streamed music, decoded clips, one-shots, 2D/3D sources, listener state, looping, fades, attenuation, and Master/Music/SFX/UI buses.
- Scene-oriented listener/source components synchronize with transforms. `AudioDebugUI` presents snapshots and mixer controls.
- Follow `examples/audio`.
- Audio loading preserves Unicode mounted physical roots. Windows uses miniaudio's native wide-file entry point; other hosts use native byte paths. Keep debug names as UTF-8 and resource diagnostics on `u8string`, never ANSI `path.string()`. Optional product ambience must contain initialization/path exceptions and release a partially initialized subsystem before returning unavailable; silence is a valid fallback, but unhandled exceptions must not outlive the registered Application.

## UI

- Keep the retained frame bridge in `engine/src/ui/retained_overlay_ui.cpp` and runtime implementation in `engine/src/ui/retained/`. Use `tree.cpp` and `context.cpp` for node lifetime and mutation deferral, `events.cpp` and `navigation.cpp` for input routing and focus, `input_field.cpp` for edits, and `text_layout.cpp` for measurement, caret hit testing, painting and IME positioning. Keep JSON parsing in the `document*` files. The public entry point is still `leisure/ui/overlay_ui.h`. See [UI design](../../../../engine/docs/ui/UI_DESIGN.md) for the source map.

- For tools that share the keyboard with a 3D viewport, call `UiContext::ClearFocus()` after a routed world click and opt in to `SetKeyboardArrowsRequireFocus(true)`. Physical arrow keys continue editing the scene until a widget or modal owns focus. Tab, Shift+Tab and controller navigation still enter the toolbar. Restore the default false setting when leaving the editor.

- `ToolUI` is backend-neutral immediate-mode development UI with windows, menus, widgets, tables, trees, canvas, images, child regions, drag/drop, and capture queries. Dear ImGui/GLFW and the graphics integrations stay internal. Call `ToolUI::ClearWindowFocus()` during the UI callback to give keyboard navigation back to the scene on startup or a viewport click. Respect mouse capture before transferring focus.
- `EngineConfig::ui_font_paths` takes UTF-8 physical paths, not resource URIs. Derive bundled fonts from `RuntimePaths::GameResourceRoot()` and encode `path.u8string()` as bytes. UI resolvers convert UTF-8 to native filesystem paths; OverlayUI reads those native paths, and ToolUI forwards UTF-8 to ImGui's Windows wide-file wrapper. Keep diagnostics UTF-8, existing platform candidates/fallback intact, and bundle the font's redistribution license. See the README UI section and `development.md` for Unicode install-path verification.
- Runtime OverlayUI uses the ordered configured faces for glyph coverage. The primary face defines the line height and baseline. Supplemental faces provide missing codepoints and are fitted to those metrics. The ToolUI font loader has its own selection and atlas. Use installed system fonts by physical path when the application does not distribute them.
- On Windows, Runtime OverlayUI shapes Thai runs with DirectWrite using the same physical face as its stb atlas. Measurement and geometry reuse a bounded line cache and glyph positions, and atlas entries share the face and glyph ID across both paths. `MeasureShapedLine` exposes logical UTF-8 clusters, cumulative widths and soft word breaks to wrapping and text editing. A missing face or rejected line uses the existing codepoint path. Windows CPU coverage belongs in `leisure_retained_overlay_ui_tests`. Other scripts and platforms keep their existing behavior.
- Runtime OverlayUI's one-time loaded-font/fallback diagnostics survive Release macro stripping and still obey `SetLogLevel`; this permits a shipped package to prove the actual loaded font. ToolUI retains the ordinary compile-time logging policy. A configured path logged by a product before initialization is not proof that the font was loaded.
- `OverlayUI` is lightweight runtime HUD drawing: panels, styled/localized text, progress bars, images, screen/world lines and labels, anchors, linear/flow layouts, and world projection. Its mutable CPU-to-GPU vertex and index uploads are isolated by the Engine frame slot; never reuse one writable dynamic geometry buffer across in-flight frames.
- Retained runtime UI builds interactive retained widgets/layout over the runtime UI path. Authored layout coordinates are logical pixels: `UiContext` divides the physical viewport and input by DPI for layout/hit testing, then the overlay renderer scales retained draw commands back to physical pixels. `InputField` owns committed UTF-8 text, caret/selection, clipboard editing, and a separate IME preedit string; platform composition updates must stay separate from committed text so candidate changes never mutate the bound value before commit. Its shared text-geometry resolver drives painting and `UiContext::GetTextInputArea`, preventing the native candidate anchor from drifting away from the rendered caret as alignment, selection, or composition changes. Engine activates native text input only while a visible, enabled, modal-allowed input field is focused. Use an anchor wrapper when a panel needs anchored placement and vertical/horizontal child layout, because one node's `LayoutMode` controls both its placement behavior and its children. Use `examples/runtime_overlay` and `retained_runtime_ui`.

- Engine wires `InputField` copy/cut/paste to `IWindow` UTF-8 clipboard operations during overlay initialization. Empty or unavailable clipboard text leaves a selected value and caret/selection intact; a later nonempty paste replaces the selection and updates two-way bindings. A standalone `UiContext` without platform callbacks uses its local fallback clipboard.
- Retained `TextData` with `UiStyle.wrap=true` shares the immediate paragraph breaker for measurement and painting. The optional third `UiContext::SetTextMeasureCallbacks` argument supplies `MeasureShapedLine` metrics in logical pixels. Shaped Thai prefers dictionary word breaks and wraps overlong words between complete clusters. Lines without usable shaped metrics use the UTF-8 word/codepoint breaker. Explicit blank lines survive. Zero-width retained text emits no text, and immediate wrapped text uses its unconstrained-width behavior. Authored and clamped widths are propagated before child measurement. Content, font size, font face, logical width or replacement measurement callbacks invalidate cached layouts. Validate wrapping in the retained UI CPU tests and the game on D3D12 and Vulkan.
- Shaped `InputField` uses the same cluster positions for click hit testing, caret movement, selection and erasure. It measures the full display string with IME preedit in place, so the drawn caret, composition underline and native candidate anchor follow the shaped line. Composition stays separate from the committed UTF-8 string until commit. Validate mixed-script editing and preedit in the retained UI CPU tests.
- Retained ScrollView/ListView clips are content-box rectangles. OverlayRenderer intersects nested clips in framebuffer pixels, aligns text against the original uncut layout rectangle, then clips each glyph and outline quad with proportional atlas-UV adjustment. Never relocate a partly visible text block to the clipped rectangle or intersect a logical command with a scaled clip. Immediate-mode text without a retained clip keeps its existing geometry and layout; no per-backend scissor ABI is involved.
- `UiContext::GetPointerCapture(pointer_id)` is a read-only query for the live node holding actual capture, excluding hover; it returns an invalid handle after release/cancellation or when no live capture exists. A gameplay input guard can combine current-position `HitTest` (logical pixels) with `GetPointerCapture(0).IsValid()` for the mouse, so a slider dragged outside its panel still blocks world wheel/orbit gestures while stale hover alone does not. `desktop_cloud/tests/ui_flow_tests.cpp` covers real slider Down, Move into empty sky, Up, and prior-hover passthrough; the existing capture implementation and routing remain unchanged.

## Terrain

- `Terrain` builds height-grid meshes, normals, sampled heights, and scene nodes from `TerrainDesc`. In `examples/terrain`, right-drag or use the arrows to look around, use the wheel to zoom, and press Space to jump. WASD uses the current camera's horizontal forward and right vectors. The example samples the sight line against the height field and temporarily shortens the orbit at a ridge without changing the requested zoom.

## Serialization

- `SerializationValue` is the JSON-like value model.
- `SaveSystem` provides versioning/migrations, checksum validation, async writes, temp-file commits, backups, and recovery. Follow `examples/serialization`.
- When `Load` succeeds with `used_backup`, the first successful write that repairs the primary should use `SaveBackupMode::PreserveExisting`. A failed repair leaves the backup available for a retry. Subsequent successful saves can resume ordinary rotation. The same mode is available for `Save` and `SaveAsync`.
- Save paths remain native `std::filesystem::path` values throughout file I/O and `.tmp`/`.bak` suffix construction. Append ASCII suffixes to the path itself; never round-trip the existing path through `path.string()`, which can reject Unicode components on Windows. Serialization regression coverage includes Chinese, spaces, and supplementary Unicode paths, replacement, failed temporary writes, async saves, and backup recovery.
