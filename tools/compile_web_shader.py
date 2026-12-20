#!/usr/bin/env python3
"""Compile a Slang entry point and normalize its *WGSL target* reflection."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from shader_artifact_manifest import _dependency_records, _source_fingerprint


# Slang assigns consecutive WGSL bindings to a combined image/sampler. Reserve
# both slots even for buffers to keep the mapping independent of stage and
# optimizer liveness. Transient data is a normal uniform, not var<immediate>.
# Applying this before compilation keeps reflection and code in lockstep.
WEB_PRELUDE = """\
#define binding(index, set) binding((index) * 2, set)
#define push_constant binding(0, 1)
"""


def property_type(value: dict) -> str:
    if value["kind"] == "scalar":
        return {"float32": "float", "int32": "int", "uint32": "int"}[
            value["scalarType"]
        ]
    if value["elementType"]["scalarType"] == "float32":
        if value["kind"] == "vector" and value["elementCount"] in (2, 3, 4):
            return f"float{value['elementCount']}"
        if value["kind"] == "matrix" and value["rowCount"] == value["columnCount"] == 4:
            return "float4x4"
    raise ValueError(f"unsupported transient property type: {value}")


def transient_layout(buffer: dict) -> dict:
    block = buffer["elementVarLayout"]["binding"]
    if block["kind"] != "uniform" or block["offset"] != 0:
        raise ValueError("expected a uniform block at group 1, binding 0")
    properties = []
    for field in buffer["elementType"]["fields"]:
        binding = field["binding"]
        if binding["kind"] != "uniform" or binding["offset"] + binding["size"] > block["size"]:
            raise ValueError(f"invalid transient field: {field['name']}")
        properties.append({
            "name": field["name"],
            "type": property_type(field["type"]),
            "offset": binding["offset"],
            "size": binding["size"],
        })
    return {"size": (block["size"] + 15) & ~15, "properties": properties}


def descriptor(param: dict) -> dict:
    value, slot = param["type"], param["binding"]
    result = {"name": param["name"], "binding": slot["index"]}
    count = slot.get("count", 1)
    if value["kind"] == "constantBuffer" and count == 1:
        result["kind"] = "uniform"
    elif value.get("baseShape") == "structuredBuffer" and count == 1:
        result["kind"] = {"read": "storage", "readWrite": "storage_rw"}[
            value.get("access", "read")
        ]
    elif value.get("combined") and count == 2:
        shape = (value["baseShape"], value.get("array", False))
        result["kind"] = "sampled"
        result["dimension"] = {
            ("texture2D", False): "2d",
            ("texture2D", True): "2d-array",
            ("textureCube", False): "cube",
        }[shape]
        result["sampler_binding"] = slot["index"] + 1
        # Scalar Sampler2D<float> is the engine's convention for D32 and
        # single-channel depth snapshots. Both need point sampling on WebGPU.
        result["unfilterable_float"] = value["resultType"]["kind"] == "scalar"
    else:
        raise ValueError(f"unsupported resource: {param['name']}")
    return result


def normalize(reflection: dict) -> dict:
    entry, = reflection["entryPoints"]
    if entry["name"] != "main" or entry["stage"] not in ("vertex", "fragment", "compute"):
        raise ValueError("expected a vertex, fragment or compute main entry point")
    bindings = []
    transient = {"size": 0, "properties": []}
    occupied = set()
    for param in reflection.get("parameters", []):
        slot = param["binding"]
        group, index = slot.get("space", 0), slot["index"]
        if slot["kind"] != "descriptorTableSlot" or (group, index) in occupied:
            raise ValueError(f"invalid or overlapping binding: {param['name']}")
        occupied.add((group, index))
        if group == 1 and index == 0 and param["type"]["kind"] == "constantBuffer":
            transient = transient_layout(param["type"])
        elif group == 0 and index % 2 == 0:
            bindings.append(descriptor(param))
        else:
            raise ValueError(f"unexpected group or binding: {param['name']}")
    return {
        "version": 1, "target": "wgsl",
        "entry": entry["name"], "stage": entry["stage"],
        "uses_vertex_input": entry["stage"] == "vertex" and any(
            p.get("binding", {}).get("kind") == "varyingInput"
            for p in entry.get("parameters", [])
        ),
        "transient": transient, "bindings": bindings,
    }


def compile_shader(slangc: str, root: Path, source: Path, output: Path) -> None:
    root, source = root.resolve(), source.resolve()
    dependencies, errors = _dependency_records(source, root)
    if errors:
        raise ValueError("\n".join(errors))
    with TemporaryDirectory() as work:
        wrapper = Path(work) / "web_entry.slang"
        wrapper.write_text(WEB_PRELUDE + f'#include "{source.as_posix()}"\n', encoding="utf-8")
        wgsl = Path(work) / "shader.wgsl"
        reflection = Path(work) / "reflection.json"
        subprocess.run([
            slangc, str(wrapper), "-entry", "main", "-target", "wgsl",
            "-matrix-layout-column-major", "-DLE_SHADER_TARGET_WEBGPU=1",
            "-DLE_SHADER_TARGET_METAL=0", "-DLE_SHADER_TARGET_D3D12=0",
            "-DLE_SHADER_TARGET_VULKAN=0", "-I", str(source.parent),
            "-reflection-json", str(reflection), "-o", str(wgsl),
        ], check=True)
        metadata = normalize(json.loads(reflection.read_text(encoding="utf-8")))
        metadata.update(
            source=source.relative_to(root).as_posix(),
            source_sha256=_source_fingerprint(source)[0],
            dependencies=dependencies,
        )
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_bytes(wgsl.read_bytes())
        output.with_suffix(".wgsl.json").write_text(
            json.dumps(metadata, indent=2) + "\n", encoding="utf-8"
        )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--slangc", default="slangc")
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        compile_shader(args.slangc, args.root, args.source, args.output)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        print(f"{args.source}: WGSL compilation failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
