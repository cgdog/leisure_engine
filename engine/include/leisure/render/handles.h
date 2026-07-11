#pragma once

#include <cstdint>

namespace leisure {

/** Opaque identifier for one compiled renderer shader stage module. */
using ShaderModuleHandle = uint32_t;
/** Opaque identifier for one high-level material shader resource. */
using ShaderHandle = uint32_t;
/** Opaque renderer mesh identifier. */
using MeshHandle = uint32_t;
/** Opaque renderer pipeline identifier. */
using PipelineHandle = uint32_t;
/** Strong identity for a renderer-owned technical graphics/compute program. */
struct TechniqueHandle {
  PipelineHandle pipeline = 0xFFFFFFFF;

  bool IsValid() const { return pipeline != 0xFFFFFFFF; }
  bool operator==(const TechniqueHandle &) const = default;
};
/** Opaque renderer texture identifier. */
using TextureHandle = uint32_t;
/** Opaque renderer material identifier. */
using MaterialHandle = uint32_t;
/** Opaque renderer buffer identifier. */
using BufferHandle = uint32_t;
/** Buffer identifier containing per-instance draw data. */
using InstanceBufferHandle = uint32_t;

/** Invalid sentinels for renderer resource handles. */
constexpr ShaderModuleHandle INVALID_SHADER_MODULE = 0xFFFFFFFF;
constexpr ShaderHandle INVALID_SHADER = 0xFFFFFFFF;
constexpr MeshHandle INVALID_MESH = 0xFFFFFFFF;
constexpr PipelineHandle INVALID_PIPELINE = 0xFFFFFFFF;
constexpr TechniqueHandle INVALID_TECHNIQUE{INVALID_PIPELINE};
/** Reserved render-pass target; invalid for material sampling. */
constexpr TextureHandle BACKBUFFER_TEXTURE = 0;
constexpr TextureHandle INVALID_TEXTURE = 0xFFFFFFFF;
constexpr MaterialHandle INVALID_MATERIAL = 0xFFFFFFFF;
constexpr BufferHandle INVALID_BUFFER = 0xFFFFFFFF;
constexpr InstanceBufferHandle INVALID_INSTANCE_BUFFER = 0xFFFFFFFF;

} // namespace leisure
