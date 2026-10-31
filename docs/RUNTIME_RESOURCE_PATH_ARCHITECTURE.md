# Runtime Resource Path Architecture

## Status

Accepted long-term design. Implementation is incremental, but no compatibility
layer is required for the APIs replaced by this design.

## Goals

- Make startup independent of the process working directory and `argv[0]`.
- Give engine code, examples, the editor, and external games one resource model.
- Keep stable logical resource names in scenes and other serialized data.
- Separate read-only engine/game content from writable user data and caches.
- Make development, installed, and packaged builds use the same path semantics.
- Produce actionable resolution diagnostics and reject mount-root escapes.

## Non-goals

- Preserving `example_paths.h`, `EngineConfig::shader_directory`, asset search
  paths, or file-path-based shader APIs.
- Falling back to the current working directory.
- Encoding source-tree paths into release executables.

## Architecture

The implementation has three layers:

1. `RuntimePaths` obtains platform paths and describes the process environment.
2. `ResourceLocator` maps logical resource identifiers to named filesystem
   mounts and enforces mount boundaries.
3. Resource loaders consume logical identifiers and use the shared locator only
   at the filesystem I/O boundary.

`ResourceManager`, renderer shader loading, shader compilation, UI rendering,
post processing, shadow systems, IBL baking, audio, serialization tooling, and
editor preview loading must not implement independent runtime-root discovery.

## Runtime paths

`RuntimePaths` is created before rendering or resource subsystems. It exposes:

- the canonical executable file and directory;
- the runtime resource root;
- engine and game read-only content roots;
- per-application user data, cache, and log roots.

The executable is discovered through the operating system (`GetModuleFileNameW`,
`_NSGetExecutablePath`, or `/proc/self/exe`). Failure is explicit; neither
`argv[0]` nor the working directory is an implicit fallback.

The standard desktop layout is:

```text
<application>/
  <executable>
  resources/
    engine/
      shaders/
      fonts/
      textures/
    game/
      shaders/
      models/
      textures/
      audio/
```

Platform code may map the logical runtime root onto a native application bundle
while preserving this layout beneath the resource root.

## UTF-8 and native path boundaries

Physical paths remain `std::filesystem::path` values for filesystem operations
and native file streams. When an internal API, shader compiler, diagnostic, or
cache key requires a string, its path encoding is explicitly UTF-8 rather than
the host ANSI codepage. The private `engine/src/core/utf8_path.h` helpers express
these boundaries:

- `PathFromUtf8(std::string_view)` constructs a native path through C++20 UTF-8
  character storage, including a view that is not NUL-terminated.
- `PathToUtf8(const std::filesystem::path&)` returns UTF-8 path bytes.
- `GenericPathToUtf8(const std::filesystem::path&)` uses generic `/` separators
  for string identities and relative artifact keys.

These helpers do not resolve resource URIs, canonicalize paths, grant mount
access, or change the existing failure policy. `ResourceLocator` still owns
resolution and mount validation. `EngineConfig::ui_font_paths` is an explicit
physical-path configuration slot: products derive bundled fonts from
`GameResourceRoot()` and pass UTF-8 bytes, preserving the existing UI fallback.

Runtime-root and mount startup logs, failed writable-directory diagnostics,
shader source/artifact/reflection lookup, compiler search paths, and renderer/RHI
directory handoffs must preserve this encoding in both directions. A correct
font path alone does not establish Unicode installation support: the process
can fail at one of these earlier startup boundaries. Do not log a path using
locale-dependent `.string()` or reconstruct a native path from UTF-8 as an
unspecified narrow string.

`leisure_utf8_path_tests` covers round trips, native binary streams, runtime
layout, and failure diagnostics using Chinese, spaces, and a supplementary
Unicode character. Relevant shader tests and a freshly packaged executable
launched from an unrelated working directory are still required to verify the
complete D3D12/Vulkan path; Windows evidence does not imply a Metal host run.

## Logical resource identifiers

Runtime-facing APIs use normalized identifiers:

```text
engine://shaders/pbr.vert.slang
game://models/player.glb
game://shaders/water.frag.slang
user://saves/slot-01.json
cache://shaders/<key>
```

Default mounts are:

| Scheme | Root | Access |
| --- | --- | --- |
| `engine` | `RuntimePaths::EngineResourceRoot()` | read-only |
| `game` | `RuntimePaths::GameResourceRoot()` | read-only |
| `user` | `RuntimePaths::UserDataRoot()` | read/write |
| `cache` | `RuntimePaths::CacheRoot()` | read/write, disposable |

Identifiers without a scheme and arbitrary absolute paths are rejected by
runtime loaders. Import/editor APIs that intentionally ingest external files
must use a separately named external-file API and must not weaken runtime
resolution policy.

Every resolved path is normalized and checked component-by-component against
its mount root. `..`, symlinks, or other forms of escape are rejected. A
resolution result contains the requested identifier, scheme, mount root,
physical candidate, existence, access policy, and error status.

## Ownership and API integration

`Engine` owns one immutable `RuntimePaths`, one `ResourceLocator`, one
`ResourceManager`, and one `RenderAssetManager`. It exposes documented
non-owning accessors. Subsystems receive references during initialization.

All shader APIs take logical resource identifiers. Built-in subsystems refer to
fixed `engine://shaders/...` identifiers; games use `game://shaders/...`.
There is no shader-directory parameter and no shader-specific path resolver.

Scenes, materials, UI documents, and other portable data store logical
identifiers. Physical paths are diagnostics and cache keys only and are never
serialized as resource identity.

## Configuration and development overrides

`EngineConfig` may explicitly override runtime roots and declare additional
named mounts. Overrides are primarily for tests, editor projects, and source
asset development. Mount names remain stable, so changing a physical root does
not change game data.

Configuration precedence is explicit configuration over the standard runtime
layout. The working directory is never consulted. Duplicate mount names are an
error rather than an order-dependent search rule.

## Build and packaging contract

CMake owns construction of the standard runtime layout. A single helper is
used by build-tree execution, installation, and CPack packaging. It copies
engine resources to `resources/engine` and target game resources to
`resources/game`. Examples use the same helper as external games.

The package verifier must confirm required engine resources exist and must run
at least one executable from a working directory outside the package.

## Diagnostics and startup validation

Startup logs the runtime and mount roots once. Missing mandatory engine mounts
or required built-in resources fail engine initialization. A resource error
reports both logical identity and the resolved physical candidate; it never
silently retries relative to the current working directory.

## Implemented migration sequence

1. Add and test `RuntimePaths`; replace duplicate executable discovery.
2. Replace `ResourcePathResolver` search paths with named `ResourceLocator`
   mounts and structured resolution errors.
3. Construct the locator and resource managers in `Engine` before dependent
   subsystems and expose documented accessors.
4. Move every shader and asset loader to logical identifiers.
5. Change CMake, install, and package layouts to `resources/engine` and
   `resources/game`.
6. Migrate all examples and editor paths, then delete `example_paths.h`,
   shader-directory APIs, working-directory fallback, and duplicate discovery.
7. Verify unit tests, a full build, packaged layout, and launch from an unrelated
   working directory.
