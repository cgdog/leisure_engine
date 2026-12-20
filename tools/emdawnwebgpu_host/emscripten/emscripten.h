#pragma once

#if !defined(LEISURE_EMDAWNWEBGPU_HOST_CHECK) || defined(__EMSCRIPTEN__)
#error "This header is only for the native Emdawnwebgpu compile check."
#endif

// The port relies on transitive libc++ includes absent from other libraries.
#include <algorithm>
#include <cstring>
#include <optional>

// The only Emscripten API used by webgpu.cpp. The native check never links.
extern "C" int emscripten_has_asyncify(void);
