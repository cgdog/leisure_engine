#!/usr/bin/env python3
"""Run built Web examples in an isolated Chromium browser on loopback.

Install with 'python -m pip install playwright Pillow'. When no system Chrome
or Edge is available, install Chromium using 'python -m playwright install chromium'.

    python tools/test_web_examples.py --examples primitives gaussian_splatting_synthetic
    python tools/test_web_examples.py --swiftshader --output artifacts/web-cpu
    python tools/test_web_examples.py --examples gaussian_splatting_bonsai --arg=--no-ui
"""

from __future__ import annotations

import argparse
from contextlib import contextmanager
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import io
import json
import os
from pathlib import Path
import re
import threading
import time
from typing import TYPE_CHECKING
from urllib.parse import quote, urlencode

if TYPE_CHECKING:
    from playwright.sync_api import Browser

ROOT = Path(__file__).resolve().parents[1]
CONFORMANCE = "leisure_rhi_conformance_tests"
TEXT_PAGES = {"events", CONFORMANCE}
GAUSSIAN_COUNTS = {"gaussian_splatting_synthetic": 2, "gaussian_splatting_bonsai": 677588}

# Both scenes look nonblank even if their assets are accidentally swapped.
# The splat renderer draws a six-vertex quad for each Gaussian.
GAUSSIAN_OBSERVER = """
(() => {
  if (!window.GPURenderPassEncoder) return;
  const draw = GPURenderPassEncoder.prototype.draw;
  GPURenderPassEncoder.prototype.draw = function(...args) {
    if (args[0] === 6 && args[1] > 1) {
      const state = window.webSmoke;
      state.gaussians = Math.max(state.gaussians || 0, args[1]);
    }
    return draw.apply(this, args);
  };
})();
"""


# Observe real canvas acquisitions followed by a queue submission. Counting
# requestAnimationFrame callbacks alone would pass an empty event loop.
GPU_OBSERVER = """
(() => {
  const state = window.webSmoke = {frames: 0, adapter: {}, errors: []};
  const fail = error => state.errors.push(String(error));
  window.addEventListener('error', event => fail(event.message));
  window.addEventListener('unhandledrejection', event => fail(event.reason));
  if (!navigator.gpu || !window.GPUCanvasContext || !window.GPUQueue) return;

  // The browser may select a different GPU even when the hint was sent.
  const requestAdapter = GPU.prototype.requestAdapter;
  GPU.prototype.requestAdapter = function(...args) {
    state.power_preference = args[0]?.powerPreference ?? "default";
    return requestAdapter.apply(this, args);
  };

  const requestDevice = GPUAdapter.prototype.requestDevice;
  GPUAdapter.prototype.requestDevice = async function(...args) {
    const device = await requestDevice.apply(this, args);
    const info = this.info || {};
    state.adapter = {
      vendor: info.vendor, architecture: info.architecture,
      description: info.description, fallback: info.isFallbackAdapter
    };
    device.addEventListener('uncapturederror', event => fail(event.error.message));
    return device;
  };

  let acquired = false;
  // Measure the intervals between canvas submissions after startup. This
  // includes frame pacing and queue backpressure, not just GPU execution.
  const warmup = 10;
  let start;
  const getCurrentTexture = GPUCanvasContext.prototype.getCurrentTexture;
  GPUCanvasContext.prototype.getCurrentTexture = function(...args) {
    const texture = getCurrentTexture.apply(this, args);
    if (this.canvas.id === 'canvas') acquired = true;
    return texture;
  };
  const submit = GPUQueue.prototype.submit;
  GPUQueue.prototype.submit = function(...args) {
    const result = submit.apply(this, args);
    if (acquired) {
      acquired = false;
      ++state.frames;
      if (state.frames === 1) state.first_submit_ms = performance.now();
      if (state.frames === warmup) start = performance.now();
      if (state.frames === TARGET_FRAMES) {
        if (state.frames > warmup) {
          const elapsed = performance.now() - start;
          state.submit_intervals = state.frames - warmup;
          if (elapsed > 0) state.submits_per_second = state.submit_intervals * 1000 / elapsed;
        }
        this.onSubmittedWorkDone().then(() => {
          requestAnimationFrame(() => requestAnimationFrame(() => state.done = true));
        }, fail);
      }
    }
    return result;
  };
})();
"""


class WebHandler(SimpleHTTPRequestHandler):
    extensions_map = {**SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm"}

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/favicon.ico":
            self.send_response(204)
            self.end_headers()
            return
        super().do_GET()


@contextmanager
def serve(root: Path):
    server = ThreadingHTTPServer(
        ("127.0.0.1", 0), partial(WebHandler, directory=str(root)))
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    try:
        yield f"http://127.0.0.1:{server.server_port}"
    finally:
        server.shutdown()
        worker.join()
        server.server_close()


def system_browser() -> Path | None:
    for folder in ("PROGRAMFILES", "PROGRAMFILES(X86)", "LOCALAPPDATA"):
        if folder not in os.environ:
            continue
        for path in ("Google/Chrome/Application/chrome.exe",
                     "Microsoft/Edge/Application/msedge.exe"):
            candidate = Path(os.environ[folder]) / path
            if candidate.is_file():
                return candidate
    return None


def capture(browser: Browser, base_url: str, name: str,
            args: argparse.Namespace) -> dict:
    from PIL import Image
    from playwright.sync_api import Error as PlaywrightError

    started = time.monotonic()
    log: list[str] = []
    errors: list[str] = []
    report = {"name": name, "errors": errors}
    page = browser.new_page(viewport={"width": args.width, "height": args.height},
                            device_scale_factor=args.dpr)
    page.set_default_timeout(args.timeout * 1000)
    page.add_init_script(GPU_OBSERVER.replace("TARGET_FRAMES", str(args.frames)))
    if name in GAUSSIAN_COUNTS:
        page.add_init_script(GAUSSIAN_OBSERVER)

    def on_console(message):
        log.append(f"[{message.type}] {message.text}")
        if message.type == "error" or re.search(
                r"GPUValidationError|WebGPU validation error|\[(error|critical)\]",
                message.text, re.IGNORECASE):
            errors.append(message.text)

    def on_page_error(exc):
        log.append(f"[pageerror] {exc.stack or exc}")
        errors.append(str(exc))

    page.on("console", on_console)
    page.on("pageerror", on_page_error)
    page.on("crash", lambda _: errors.append("Browser page crashed"))
    page.on("response", lambda response: errors.append(
        f"HTTP {response.status} {response.url}") if response.status >= 400 else None)
    query = urlencode({"arg": args.arg}, doseq=True)
    try:
        page.goto(f"{base_url}/{quote(name)}.html?{query}", wait_until="commit")
        page.wait_for_function("""kind => {
            const state = window.webSmoke;
            if (!state) return false;
            if (state.errors.length || state.done) return true;
            const panel = document.querySelector('#status');
            const message = panel && !panel.hidden ? panel.textContent : '';
            if (kind === 'events')
                return message.includes('score listener is now detached');
            if (kind === 'leisure_rhi_conformance_tests')
                return message.includes('[  PASSED  ]') || message.includes('FAILED TEST');
            return !navigator.gpu || (message && !message.startsWith('Loading '));
        }""", arg=name)
    except PlaywrightError as exc:
        errors.append(str(exc))

    try:
        # Preserve screenshots and diagnostic text on failed runs as well.
        state = page.evaluate("""() => ({
            ...window.webSmoke,
            status: document.querySelector('#status:not([hidden])')?.textContent || '',
            gpu: !!navigator.gpu,
            jspi: !!WebAssembly.Suspending,
            canvas: [document.querySelector('#canvas')?.width,
                     document.querySelector('#canvas')?.height]
        })""")
        errors.extend(state.pop("errors", []))
        report.update(state)
        if name == "events":
            if not all(expected in state["status"] for expected in (
                    "Score changed: 0 -> 10", "typed event delivered",
                    "score listener is now detached")) or "10 -> 20" in state["status"]:
                errors.append("Unexpected event subscription output")
        elif name == CONFORMANCE:
            if not re.search(r"\[  PASSED  \]\s+[1-9]", state["status"]) or (
                    "[  FAILED  ]" in state["status"]):
                errors.append("RHI conformance tests did not pass")
        else:
            if not state["gpu"] or not state["jspi"]:
                errors.append("WebGPU or WebAssembly JSPI is unavailable")
            if not state.get("done") or state["frames"] < args.frames:
                errors.append(f"Only {state['frames']} frames observed")
            if state["status"]:
                errors.append(state["status"])
            if name in GAUSSIAN_COUNTS and not any(
                    arg.startswith("--asset=") or arg == "--instances" for arg in args.arg):
                expected = GAUSSIAN_COUNTS[name]
                if state.get("gaussians") != expected:
                    errors.append(f"Expected {expected} Gaussians, drew {state.get('gaussians', 0)}")
            if not args.arg and state.get("power_preference") != "high-performance":
                errors.append("Expected a high-performance adapter request at startup")
            adapter = state["adapter"]
            architecture = adapter.get("architecture", "").lower()
            if not args.swiftshader and (adapter.get("fallback") or
                                         architecture == "swiftshader"):
                errors.append("Software adapter selected for hardware test")
            if args.swiftshader and architecture and architecture != "swiftshader":
                errors.append("SwiftShader requested but a different adapter was used")
        path = args.output / f"{name}.png"
        target = page if name in TEXT_PAGES else page.locator("#canvas")
        pixels = target.screenshot(path=path, timeout=15000)
        report["screenshot"] = path.name
        with Image.open(io.BytesIO(pixels)) as image:
            rgb = image.convert("RGB")
            extrema = rgb.getextrema()
            report["channel_ranges"] = extrema
            if max(high - low for low, high in extrema) < 8:
                errors.append("Blank or nearly uniform screenshot")
            # A visible ImGui inspector can conceal a missing runtime overlay.
            # Sample the retained list or HUD away from that inspector.
            if name in ("retained_runtime_ui", "runtime_overlay") and (
                    args.width >= 960 and args.height >= 600):
                w, h = rgb.size
                area = (w // 2, 0, 3 * w // 4, h // 2)
                overlay = rgb.crop(area).getextrema()
                report["overlay_ranges"] = overlay
                if max(high - low for low, high in overlay) < 32:
                    errors.append("Missing runtime overlay outside the ImGui panel")
    except PlaywrightError as exc:
        errors.append(str(exc))
    finally:
        page.close()

    report["elapsed_seconds"] = round(time.monotonic() - started, 3)
    report["errors"] = list(dict.fromkeys(errors))
    report["passed"] = not report["errors"]
    (args.output / f"{name}.log").write_text("\n".join(log) + "\n", encoding="utf-8")
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT / "build/web/bin")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/web-smoke")
    parser.add_argument("--browser", type=Path, default=system_browser())
    parser.add_argument("--examples", nargs="+", help="Target names without .html")
    parser.add_argument("--arg", action="append", default=[], help="Example argument")
    parser.add_argument("--frames", type=int, default=5,
                        help="Canvas submissions to await. Above 10, report the rate after warmup.")
    parser.add_argument("--timeout", type=int, default=90, help="Seconds per example")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--dpr", type=float, default=1.0)
    parser.add_argument("--swiftshader", action="store_true", help="Use software WebGPU")
    parser.add_argument("--headed", action="store_true")
    args = parser.parse_args()
    if args.frames < 2 or min(args.width, args.height, args.dpr, args.timeout) <= 0:
        parser.error("Use at least two frames and positive sizes, DPR and timeout")
    pages = {page.stem for page in args.root.glob("*.html") if page.is_file()}
    names = args.examples or sorted(pages - {"index", CONFORMANCE})
    if not names:
        parser.error(f"No built examples in {args.root}")
    missing = sorted(set(names) - pages)
    if missing:
        parser.error(f"Missing pages: {', '.join(missing)}")
    try:
        import PIL
        from playwright.sync_api import sync_playwright
    except ImportError:
        parser.error("Install dependencies with python -m pip install playwright Pillow")
    args.output.mkdir(parents=True, exist_ok=True)
    flags = ["--enable-gpu"]
    if args.swiftshader:
        flags += ["--enable-unsafe-webgpu", "--use-angle=swiftshader",
                  "--use-webgpu-adapter=swiftshader", "--enable-unsafe-swiftshader"]
    elif os.name == "nt":
        # Windows Chromium chooses one GPU for the entire browser process.
        # Apply the engine default only to this isolated test browser.
        gpu_options = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
        gpu_options.add_argument("--gpu-preference", default="high-performance")
        preference, _ = gpu_options.parse_known_args(args.arg)
        if preference.gpu_preference.lower() == "high-performance":
            flags.append("--force-high-performance-gpu")

    with serve(args.root.resolve()) as base_url, sync_playwright() as playwright:
        browser = playwright.chromium.launch(
            executable_path=args.browser, headless=not args.headed, args=flags)
        results = []
        report = {"browser": browser.version, "swiftshader": args.swiftshader,
                  "force_high_performance_gpu": "--force-high-performance-gpu" in flags,
                  "args": args.arg, "requested_frames": args.frames, "examples": results}
        report_path = args.output / "report.json"
        for name in names:
            result = capture(browser, base_url, name, args)
            results.append(result)
            status = "PASS" if result["passed"] else "FAIL"
            print(f"{status} {name} ({result.get('frames', 0)} frames, "
                  f"{result['elapsed_seconds']}s)", flush=True)
            for error in result["errors"][:3]:
                print(f"  {error[:380]}", flush=True)
            report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        browser.close()

    passed = sum(result["passed"] for result in results)
    print(f"{passed}/{len(names)} passed. Report at {report_path}")
    return 0 if passed == len(names) else 1


if __name__ == "__main__":
    raise SystemExit(main())
