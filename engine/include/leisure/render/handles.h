#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <ostream>

namespace leisure {

/** Invalid slot index shared by renderer resource handles. */
inline constexpr uint32_t kInvalidRendererHandleIndex =
    std::numeric_limits<uint32_t>::max();

/**
 * Strong, generational identity for one renderer resource family.
 *
 * Tag keeps unrelated resource kinds incompatible at compile time. Index and
 * generation together prevent a destroyed slot from aliasing a later resource
 * that reuses the same index.
 */
template <typename Tag>
struct RendererHandle {
  uint32_t index = kInvalidRendererHandleIndex;
  uint32_t generation = 0;

  /** Returns whether this is a syntactically valid resource identity. */
  constexpr bool IsValid() const {
    return index != kInvalidRendererHandleIndex && generation != 0;
  }

  /** Creates a handle from an allocator-owned index and generation. */
  static constexpr RendererHandle FromParts(uint32_t index,
                                            uint32_t generation) {
    return RendererHandle{index, generation};
  }

  /** Creates a handle from its stable packed diagnostic/serialization value. */
  static constexpr RendererHandle FromPacked(uint64_t packed) {
    return RendererHandle{
        static_cast<uint32_t>(packed >> 32u),
        static_cast<uint32_t>(packed),
    };
  }

  /** Returns the stable packed index/generation value for diagnostics. */
  constexpr uint64_t ToPacked() const {
    return (static_cast<uint64_t>(index) << 32u) |
           static_cast<uint64_t>(generation);
  }

  explicit constexpr operator uint64_t() const { return ToPacked(); }
  constexpr bool operator==(const RendererHandle &) const = default;
};

template <typename Tag>
std::ostream &operator<<(std::ostream &stream, RendererHandle<Tag> handle) {
  return stream << handle.index << ':' << handle.generation;
}

struct ShaderModuleHandleTag;
struct ShaderHandleTag;
struct MeshHandleTag;
struct PipelineHandleTag;
struct TextureHandleTag;
struct MaterialHandleTag;
struct BufferHandleTag;
struct GaussianHandleTag;
/** Opaque generational identity for an immutable Gaussian asset. */
using GaussianHandle = RendererHandle<GaussianHandleTag>;
inline constexpr GaussianHandle INVALID_GAUSSIAN{};

/** Opaque identifier for one compiled renderer shader stage module. */
using ShaderModuleHandle = RendererHandle<ShaderModuleHandleTag>;
/** Opaque identifier for one high-level material shader resource. */
using ShaderHandle = RendererHandle<ShaderHandleTag>;
/** Opaque renderer mesh identifier. */
using MeshHandle = RendererHandle<MeshHandleTag>;
/** Opaque renderer pipeline identifier. */
using PipelineHandle = RendererHandle<PipelineHandleTag>;
/** Opaque renderer texture identifier. */
using TextureHandle = RendererHandle<TextureHandleTag>;
/** Opaque renderer material identifier. */
using MaterialHandle = RendererHandle<MaterialHandleTag>;
/** Opaque renderer buffer identifier. */
using BufferHandle = RendererHandle<BufferHandleTag>;
/** Instance data uses the same renderer buffer registry and identity. */
using InstanceBufferHandle = BufferHandle;

/** Strong identity for a renderer-owned technical graphics/compute program. */
struct TechniqueHandle {
  PipelineHandle pipeline;

  bool IsValid() const { return pipeline.IsValid(); }
  bool operator==(const TechniqueHandle &) const = default;
};

/** Invalid sentinels for renderer resource handles. */
inline constexpr ShaderModuleHandle INVALID_SHADER_MODULE{};
inline constexpr ShaderHandle INVALID_SHADER{};
inline constexpr MeshHandle INVALID_MESH{};
inline constexpr PipelineHandle INVALID_PIPELINE{};
inline constexpr TechniqueHandle INVALID_TECHNIQUE{};
/** Reserved render-pass target; invalid for material sampling. */
inline constexpr TextureHandle BACKBUFFER_TEXTURE =
    TextureHandle::FromParts(0, 1);
inline constexpr TextureHandle INVALID_TEXTURE{};
inline constexpr MaterialHandle INVALID_MATERIAL{};
inline constexpr BufferHandle INVALID_BUFFER{};
inline constexpr InstanceBufferHandle INVALID_INSTANCE_BUFFER{};

} // namespace leisure

namespace std {

template <typename Tag>
struct hash<leisure::RendererHandle<Tag>> {
  size_t operator()(leisure::RendererHandle<Tag> handle) const noexcept {
    return hash<uint64_t>{}(handle.ToPacked());
  }
};

} // namespace std
