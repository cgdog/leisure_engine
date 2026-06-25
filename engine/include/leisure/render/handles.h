#pragma once

#include <cstdint>

namespace leisure {

using ShaderHandle = uint32_t;
using MeshHandle = uint32_t;
using PipelineHandle = uint32_t;
using TextureHandle = uint32_t;
using MaterialHandle = uint32_t;
using BufferHandle = uint32_t;
using InstanceBufferHandle = uint32_t;

constexpr ShaderHandle INVALID_SHADER = 0xFFFFFFFF;
constexpr MeshHandle INVALID_MESH = 0xFFFFFFFF;
constexpr PipelineHandle INVALID_PIPELINE = 0xFFFFFFFF;
// Reserved render-pass target. It is not valid for material sampling.
constexpr TextureHandle BACKBUFFER_TEXTURE = 0;
constexpr TextureHandle INVALID_TEXTURE = 0xFFFFFFFF;
constexpr MaterialHandle INVALID_MATERIAL = 0xFFFFFFFF;
constexpr BufferHandle INVALID_BUFFER = 0xFFFFFFFF;
constexpr InstanceBufferHandle INVALID_INSTANCE_BUFFER = 0xFFFFFFFF;

} // namespace leisure
