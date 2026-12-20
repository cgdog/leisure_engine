# Example fixed-frame smoke testing

This document defines the current lightweight visual/performance smoke flow for
development examples. It is intentionally a guardrail, not a full RHI
conformance suite.

## Scope

The smoke runner currently covers:

- `primitives`
- `gltf_demo`
- `directional_shadow`
- `post_processing`
- `pbr_refraction`
- `pbr_scattering`
- `gaussian_splatting_synthetic` (offline, two built-in Gaussians)
- `gaussian_splatting_bonsai` (opt in with a local Bonsai model)

The default native smoke set includes the synthetic scene and omits Bonsai.
To test both scenes, build both targets, [prepare the Bonsai asset](../examples/gaussian_splatting/README.md)
and pass the two target names explicitly. Set `--bin-dir` to the directory
containing the executables, such as `build/bin/Debug` for Visual Studio.

```sh
python tools/example_smoke_runner.py --bin-dir build/bin --examples gaussian_splatting_synthetic,gaussian_splatting_bonsai
```

Keep separate baseline images and manifest keys for the two target names.

The `retained_runtime_ui` example has a dedicated screenshot validator because
it checks UI layout regions rather than scene geometry or perf-report schema.
Its no-window validator self-test is part of the `example_smoke_no_window`
label, and its display-enabled screenshot test is registered with
`LEISURE_ENABLE_DISPLAY_SMOKE_TESTS=ON`.

Each example supports the shared runtime options from
`examples/common/example_runtime_options.h`:

- `--fixed-frame N`
- `--fixed-dt SECONDS`
- `--screenshot PATH`
- `--exit-after-screenshot`
- `--perf-report PATH`

The default CTest coverage does not open a window. It only checks that the
Python tools and command construction continue to work.

## Build

```sh
cmake -S . -B build -DLEISURE_BUILD_TESTS=ON
cmake --build build --target primitives gltf_demo post_processing
```

Run the no-window tool checks:

```sh
ctest --test-dir build \
  -L example_smoke_no_window \
  --output-on-failure
```

The no-window lane includes a display-style dry-run with the
`rhi_conformance_window_config` label. It does not open a window, but it
validates that the generated fixed-frame commands still include screenshot
capture, exit-after-screenshot, perf-report output, baseline/manifest wiring,
and screenshot-variation options. This catches configuration regressions
before the display-enabled lane runs on a machine with presentation support.

## Generate current artifacts

This command runs the examples, captures fixed-frame screenshots, writes
`PerformanceStats` snapshots, validates the perf-report schema, and stores
logs and a summary under `artifacts/`.

```sh
tools/example_smoke_runner.py \
  --bin-dir build/bin \
  --artifact-dir artifacts/example_smoke/current \
  --examples primitives,gltf_demo,post_processing
```

Expected files:

- `artifacts/example_smoke/current/<example>.bmp`
- `artifacts/example_smoke/current/<example>.perf.json`
- `artifacts/example_smoke/current/<example>.run.log`
- `artifacts/example_smoke/current/summary.json`

The perf report uses `schema_version: 8`. It records the actual `rhi_device`
adapter name and `render_width`/`render_height`, so hybrid-GPU and resolution
comparisons do not silently measure different hardware or workloads.
The runner fails the example if the
report is missing required draw-count, CPU/GPU RenderGraph timing,
RenderGraph timing summary, CPU scope timing summary, or transient-pool
telemetry fields. It also requires CPU process/tracked allocation memory
and GPU usage/budget fields, with allocator-detail availability reported
explicitly. The summary objects record CPU/GPU pass counts, CPU scope
counts, total time, max time, and whether GPU timing data was available for
that frame. Transient-pool telemetry also records sampled oversized texture
reuse rejections, which marks missed reuse opportunities that still need
texture view/subrect semantics before they can execute safely.

Baseline directories use `manifest.json` with `schema_version: 1` to record
the reviewed screenshot file name, byte size, and SHA-256 for each example.
When a manifest exists, the runner validates it before diffing. Use
`--require-reviewed-baseline` to fail when the manifest or example entry is
missing.

For display jobs that should catch blank present/capture output before a
baseline exists, add `--require-screenshot-variation`. This checks that each
captured BMP has at least two RGB colors and at least one RGB channel with a
non-zero range by default. Tune those thresholds with
`--min-screenshot-unique-rgb` and `--min-screenshot-channel-range` only for
known-specialized smoke scenes.

Use `--validate-command-contract` with `--dry-run` when adding or changing
fixed-frame smoke CTest wiring. The runner records `command_contract_valid` and
fails if any generated command stops passing the required fixed-frame,
screenshot, exit, or perf-report arguments.

## Accept or update baselines

Only update baselines after visually inspecting the current screenshots and
confirming the change is intentional.

```sh
tools/example_smoke_runner.py \
  --bin-dir build/bin \
  --artifact-dir artifacts/example_smoke/current \
  --baseline-dir artifacts/example_smoke/baseline \
  --update-baseline \
  --examples primitives,gltf_demo,post_processing
```

`--update-baseline` copies successful current screenshots to
`<baseline-dir>/<example>.bmp`, updates `<baseline-dir>/manifest.json`, and
skips diffing for that run. Keep the baseline directory as a CI artifact or a
deliberately reviewed golden-data location; do not accidentally treat transient
current artifacts as baselines.

## Compare against baselines

```sh
tools/example_smoke_runner.py \
  --bin-dir build/bin \
  --artifact-dir artifacts/example_smoke/current \
  --baseline-dir artifacts/example_smoke/baseline \
  --require-baseline \
  --require-reviewed-baseline \
  --examples primitives,gltf_demo,post_processing
```

The runner calls `tools/screenshot_diff.py` for each baseline. Diff artifacts
are written beside the current screenshots:

- `<example>.diff.json`
- `<example>.diff.bmp`
- `<example>.diff.log`

The current default thresholds are intentionally lenient enough for early
smoke use:

- `--max-channel-delta 4`
- `--max-mean-delta 0.25`
- `--max-mismatch-ratio 0.001`

Tighten thresholds only after the examples and target backend are stable.

## CI guidance

Use two lanes:

- No-window lane: configure with `LEISURE_BUILD_TESTS=ON` and run the CTest
  self-tests/dry-run checks. The runner self-test also validates a synthetic
  perf-report schema. The display-style dry-run validates command construction
  for the future presentation lane without opening a window. This should be
  part of normal engine tests.
- Display-enabled lane: configure with
  `-DLEISURE_ENABLE_DISPLAY_SMOKE_TESTS=ON`, optionally set
  `-DLEISURE_DISPLAY_SMOKE_EXAMPLES=primitives,gltf_demo,post_processing`,
  and run:

```sh
ctest --test-dir build -L example_smoke_display --output-on-failure
```

The default display CTest runs `primitives` only to keep the first present-path
smoke quick. Set `LEISURE_DISPLAY_SMOKE_BASELINE_DIR` and
`LEISURE_REQUIRE_DISPLAY_SMOKE_BASELINE=ON` when a CI lane has reviewed
baselines and should hard-fail on missing or mismatched screenshots. Also set
`LEISURE_REQUIRE_DISPLAY_SMOKE_REVIEWED_BASELINE=ON` to require matching
manifest entries. Set
`LEISURE_REQUIRE_DISPLAY_SMOKE_SCREENSHOT_VARIATION=ON` when the selected smoke
scene is expected to render visible geometry and a uniform clear-color capture
should fail. Upload the full `build/test_artifacts/example_smoke_display`
directory.

For a backend-contract-focused presentation check, also enable
`-DLEISURE_ENABLE_RHI_WINDOW_CONFORMANCE=ON` on display-capable machines and
run the `rhi_conformance_window` label. That lane uses a minimal
window/swapchain acquire-clear-capture-present path with a validated summary
artifact, while this example smoke flow validates real example rendering
behavior and reviewed screenshots.

To validate the retained runtime UI example directly:

```sh
./build/bin/retained_runtime_ui \
  --screenshot build/screenshots/retained_runtime_ui.bmp
python3 examples/retained_runtime_ui/validate_screenshot.py \
  --screenshot build/screenshots/retained_runtime_ui.bmp
```

Do not use this example smoke flow as the only backend portability gate. RHI
conformance should move toward offscreen tests for buffer upload/readback,
texture upload/sample, render targets, depth, compute, bind groups, and
screenshot/readback behavior.
