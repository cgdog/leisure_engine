#pragma once

#include <cstdint>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/render/handles.h>

namespace leisure {

struct OverlayGpuVertex {
    Vec2 position = Vec2(0.0f);
    Vec2 uv = Vec2(0.0f);
    Vec4 color = Vec4(1.0f);
    Vec4 params = Vec4(0.0f);
};

struct OverlayGpuBatch {
    TextureHandle texture = INVALID_TEXTURE;
    uint32_t first_index = 0;
    uint32_t index_count = 0;
};

struct RuntimeOverlayDrawData {
    PipelineHandle pipeline = INVALID_PIPELINE;
    BufferHandle vertex_buffer = INVALID_BUFFER;
    BufferHandle index_buffer = INVALID_BUFFER;
    uint32_t vertex_count = 0;
    uint32_t index_count = 0;
    TextureHandle fallback_texture = INVALID_TEXTURE;
    std::vector<OverlayGpuBatch> batches;
};

}  // namespace leisure
