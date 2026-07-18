#if defined(_MSC_VER)
#pragma warning(disable : 4701)
#pragma warning(push, 0)
#endif

#define STB_VORBIS_HEADER_ONLY
#include LEISURE_STB_VORBIS_SOURCE

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include LEISURE_STB_VORBIS_SOURCE

#if defined(_MSC_VER)
#pragma warning(pop)
#endif
