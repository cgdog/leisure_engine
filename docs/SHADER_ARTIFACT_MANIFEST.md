# Shader artifact manifest

`engine/shaders/shader_artifacts.json` records the checked-in offline shader
artifacts for the current Vulkan path. It is a small release and CI guardrail:
every `.slang` file under `engine/shaders/` must have a matching `.spv`
artifact. Schema version 2 records source and artifact size/SHA-256 together
with the normalized path, size, and SHA-256 of every recursive literal include.

This manifest is separate from the runtime shader artifact cache. Runtime cache
entries are backend/permutation specific and can be rebuilt on demand. The
offline manifest tracks the shader files shipped with examples, tests, and
packages so stale or missing `.spv` files are caught before runtime.

## Update

After editing engine shaders, rebuild the SPIR-V artifacts:

```sh
engine/shaders/compile_shaders.sh
```

The script compiles every `.slang` file to the adjacent `.spv`, then rewrites
and validates `engine/shaders/shader_artifacts.json`.

To update only the manifest after intentionally changing existing artifacts:

```sh
tools/shader_artifact_manifest.py \
  --shader-root engine/shaders \
  --manifest engine/shaders/shader_artifacts.json \
  --write \
  --validate
```

## Validate

Normal CTest runs register two no-window checks when `LEISURE_BUILD_TESTS=ON`:

```sh
ctest --test-dir build -L shader_artifacts --output-on-failure
```

The check fails when:

- a `.slang` file has no adjacent `.spv`;
- the manifest is missing a source or has an unknown source;
- a `.spv` exists without a matching `.slang`;
- source or artifact size/hash no longer matches the manifest.
- a recursive include is missing, escapes `engine/shaders`, or uses a
  non-literal path;
- an included `.slangh` file no longer matches its recorded size/hash.

## Future Work

The current manifest is SPIR-V-only because Vulkan is the implemented graphics
backend. As Metal and D3D12 become first-class, extend the schema with per-target
artifact records, compiler identity, debug/release policy, and reflection
metadata rather than adding backend-specific ad hoc lists.
