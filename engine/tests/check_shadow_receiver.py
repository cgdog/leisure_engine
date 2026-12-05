"""Display conformance for real receiver geometry and light-direction shadows."""
from pathlib import Path
import json
import struct
import subprocess
import sys


def pixels(path):
    data = path.read_bytes()
    if data[:2] != b"BM":
        raise ValueError(f"{path} is not a BMP screenshot")
    offset = struct.unpack_from("<I", data, 10)[0]
    width, height, _, bits = struct.unpack_from("<iiHH", data, 18)
    if bits not in (24, 32) or (width, abs(height)) != (384, 256):
        raise ValueError(f"Unexpected screenshot format at {path}")
    step = bits // 8
    stride = ((width * bits + 31) // 32) * 4
    return [tuple(data[i:i + 3][::-1])
            for y in range(abs(height))
            for x in range(width)
            for i in (offset + y * stride + x * step,)]


def inspect_pair(off, on):
    red = sum(r > 1.4 * g and r > 1.7 * b and r > 64 for r, g, b in off)
    lit_ground = [i for i, (r, g, b) in enumerate(off)
                  if max(r, g, b) - min(r, g, b) < 6 and min(r, g, b) > 100]
    shadowed = sum(min(off[i]) - max(on[i]) > 15 for i in lit_ground)
    assert red > 350, f"Red cube missing: {red} pixels"
    assert len(lit_ground) > 2000, f"Ground missing: {len(lit_ground)} pixels"
    assert 50 < shadowed < len(lit_ground) * .7, f"No localized cast shadow: {shadowed}"
    return dict(red_cube_pixels=red, lit_ground_pixels=len(lit_ground), projected_shadow_pixels=shadowed)


def main():
    exe, backend, output = sys.argv[1:]
    root = Path(output)
    images = {}
    result = {}
    for initial in ("on", "off"):
        case = root / initial
        case.mkdir(parents=True, exist_ok=True)
        for phase in range(3):
            (case / f"phase{phase}.bmp").unlink(missing_ok=True)
        run = subprocess.run([exe, backend, initial, str(case)], stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=40, check=False)
        (case / "native.log").write_bytes(run.stdout)
        print(run.stdout.decode(errors="replace"))
        run.check_returncode()
        images[initial] = [pixels(case / f"phase{i}.bmp") for i in range(3)]
    on, off = images["on"], images["off"]
    for key, dark, bright in (("cold_on", on[0], on[1]), ("cold_off", off[1], off[0]),
                              ("enabled_again", on[2], on[1]), ("disabled_again", off[1], off[2])):
        result[key] = inspect_pair(bright, dark)
    for label, image in (("warm_off", on[1]), ("off_after_reenable", off[2])):
        changed = sum(max(abs(x - y) for x, y in zip(a, b)) > 2
                      for a, b in zip(image, off[0]))
        result[label] = dict(changed_pixels=changed)
        assert changed <= len(image) * .002, f"{label} differs from cold off on {changed} pixels"
    (root / "pixel_results.json").write_text(json.dumps(result, indent=2), encoding="utf8")


if __name__ == "__main__":
    main()
