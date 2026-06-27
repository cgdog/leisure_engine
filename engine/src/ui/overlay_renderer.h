#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/rhi/rhi_texture.h>
#include <leisure/ui/overlay_ui.h>

#include "ui/overlay_draw_data.h"

namespace leisure {

class IRHIDevice;
class IRenderer;
class Renderer;
class RenderGraph;

class OverlayRenderer final : public OverlayUI {
public:
    bool Initialize(IRenderer* renderer, IRHIDevice* device,
                    const std::string& shader_directory);
    void Cleanup();

    void BeginFrame(uint32_t width, uint32_t height, float dpi_scale);
    bool HasDrawCommands() const { return !indices_.empty(); }
    OverlayUI& GetUI() { return *this; }
    void AddRenderGraphPass(RenderGraph& graph, uint32_t image_index);

    Vec2 GetDisplaySize() const override { return display_size_; }
    float GetDPIScale() const override { return dpi_scale_; }
    WorldToScreenResult WorldToScreen(
        const Vec3& world_position, const FrameParams& frame,
        const RenderViewport& viewport = {}) const override;
    void RectFilled(
        const UIRect& rect, const UIColor& color,
        float radius = 0.0f) override;
    void RectOutline(
        const UIRect& rect, const UIColor& color,
        float thickness = 1.0f,
        float radius = 0.0f) override;
    void Line(
        Vec2 start, Vec2 end, const UIColor& color,
        float thickness = 1.0f) override;
    void Image(
        TextureHandle texture, const UIRect& rect,
        const UIColor& tint = {}) override;
    void Text(
        Vec2 position, std::string_view text,
        const OverlayTextStyle& style = {},
        UIAnchor anchor = UIAnchor::TopLeft) override;
    Vec2 MeasureText(
        std::string_view text,
        const OverlayTextStyle& style = {}) const override;

private:
    struct Glyph {
        Vec2 uv_min = Vec2(0.0f);
        Vec2 uv_max = Vec2(0.0f);
        float advance = 0.0f;
    };

    bool CreatePipeline(const std::filesystem::path& shader_directory);
    bool CreateBuiltinTextures();
    bool EnsureBuffers();
    void AddQuad(TextureHandle texture, const UIRect& rect,
                 const Vec2& uv_min, const Vec2& uv_max,
                 const UIColor& color);
    void AddQuad(TextureHandle texture, const std::array<Vec2, 4>& corners,
                 const Vec2& uv_min, const Vec2& uv_max,
                 const UIColor& color);
    void AddConvexPolygon(TextureHandle texture, std::span<const Vec2> points,
                          const UIColor& color);
    void AddTextGeometry(Vec2 position, std::string_view text,
                         const OverlayTextStyle& style,
                         const UIColor& color);
    Vec2 ToClipPosition(Vec2 pixel_position) const;
    Glyph GetGlyph(char character) const;

    IRenderer* renderer_ = nullptr;
    Renderer* renderer_impl_ = nullptr;
    IRHIDevice* device_ = nullptr;

    Vec2 display_size_ = Vec2(1.0f);
    float dpi_scale_ = 1.0f;

    ShaderHandle vertex_shader_ = INVALID_SHADER;
    ShaderHandle fragment_shader_ = INVALID_SHADER;
    PipelineHandle pipeline_ = INVALID_PIPELINE;
    BufferHandle vertex_buffer_ = INVALID_BUFFER;
    BufferHandle index_buffer_ = INVALID_BUFFER;
    size_t vertex_buffer_capacity_ = 0;
    size_t index_buffer_capacity_ = 0;

    std::unique_ptr<IRHITexture> white_texture_;
    std::unique_ptr<IRHITexture> font_texture_;
    std::unique_ptr<IRHISampler> overlay_sampler_;
    TextureHandle white_texture_handle_ = INVALID_TEXTURE;
    TextureHandle font_texture_handle_ = INVALID_TEXTURE;

    std::array<Glyph, 96> glyphs_{};
    std::vector<OverlayGpuVertex> vertices_;
    std::vector<uint32_t> indices_;
    std::vector<OverlayGpuBatch> batches_;
    RuntimeOverlayDrawData draw_data_;
};

}  // namespace leisure
