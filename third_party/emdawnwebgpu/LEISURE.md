# Leisure Engine integration

The vendored port comes from the [Dawn v20261105.214757 release](https://github.com/google/dawn/releases/download/v20261105.214757/emdawnwebgpu_pkg-v20261105.214757.zip).
Emscripten 7.0.5 pins this version. The upstream ZIP has SHA-512

```
ad5cfd55ee87d4b878360a180295e368eca53677c97029e7ab40f6a1b655b41d40579f3290edc9d4ba4d48246367860c893dd475bb0a71dd78c491a0e69a364c
```

Use `Get-FileHash -Algorithm SHA512 <zip>` or `sha512sum <zip>` before
extracting. Keep the original licenses in `webgpu/src/LICENSE` and
`webgpu_cpp/LICENSE`.

Leisure changes the future table in `webgpu/src/library_webgpu.js`. A
zero-timeout `WaitAny` may finish in C++ without the JavaScript wait path
running. Each settled promise now removes its own entry. An absent ID still
means completion to `emwgpuWaitAny`.

When updating Dawn, check whether upstream has addressed this case before
carrying the patch forward. Rebuild the Web examples, run the browser RHI
tests and verify that repeated frame submissions release settled futures.
