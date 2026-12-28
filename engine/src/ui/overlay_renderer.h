#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <leisure/rhi/rhi_texture.h>
#include <leisure/ui/overlay_ui.h>

#include "ui/overlay_draw_data.h"
#ifdef _WIN32
#include "ui/windows_text_shaper.h"
#endif

struct stbtt_fontinfo;

namespace leisure {

class IRHIDevice;
class InputSystem;
class Renderer;
class RenderGraph;

class OverlayRenderer final : public OverlayUI {
public:
    bool Initialize(Renderer* renderer, IRHIDevice* device,
                    const std::vector<std::string>& font_paths);
    void Cleanup();

    void BeginFrame(uint32_t width, uint32_t height, float dpi_scale,
                    uint32_t frame_slot);
    bool HasDrawCommands() const { return !indices_.empty(); }
    OverlayUI& GetUI() { return *this; }
    void BuildRetainedOverlay(InputSystem* input_system, float dt);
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
    float MeasureLineHeight(
        const OverlayTextStyle& style = {}) const override;
    std::optional<OverlayShapedLine> MeasureShapedLine(
        std::string_view text, const OverlayTextStyle& style) const override;

private:
    static constexpr uint32_t kFontFileFaceIndex = 0;
    struct FontInfoDeleter {
        void operator()(::stbtt_fontinfo* info) const;
    };
    struct FontFace {
        std::vector<uint8_t> data;
        std::unique_ptr<::stbtt_fontinfo, FontInfoDeleter> info;
        float scale = 1.0f;
#ifdef _WIN32
        mutable std::unique_ptr<detail::windows_text::DirectWriteFace> shaper;
        std::filesystem::path path;
        mutable bool tried_shaper = false;
#endif
    };
    struct Glyph {
        Vec2 uv_min = Vec2(0.0f);
        Vec2 uv_max = Vec2(0.0f);
        Vec2 size = Vec2(0.0f);
        Vec2 offset = Vec2(0.0f);
        float advance = 0.0f;
        bool visible = false;
    };
    struct TextMetrics {
        Vec2 layout_size = Vec2(0.0f);
        Vec2 visible_min = Vec2(0.0f);
        Vec2 visible_max = Vec2(0.0f);
        bool has_visible = false;
    };
#ifdef _WIN32
    struct PositionedGlyph {
        const Glyph* glyph;
        Vec2 position;
    };
    struct ShapedOverlayLine {
        float advance = 0.0f;
        std::vector<PositionedGlyph> glyphs;
        std::vector<detail::windows_text::Cluster> clusters;
    };
    struct TextKeyHash {
        using is_transparent = void;
        size_t operator()(std::string_view text) const {
            return std::hash<std::string_view>{}(text);
        }
    };
    const ShapedOverlayLine* FindShapedLine(std::string_view line) const;
    std::optional<ShapedOverlayLine> ShapeLine(std::string_view line) const;
    bool AppendShapedThaiRun(std::string_view line, size_t start, size_t end,
                              ShapedOverlayLine& line_layout) const;
#endif
    struct DynamicBufferSlot {
        BufferHandle vertex_buffer = INVALID_BUFFER;
        BufferHandle index_buffer = INVALID_BUFFER;
        size_t vertex_capacity = 0;
        size_t index_capacity = 0;
    };

    bool CreatePipeline();
    bool CreateBuiltinTextures(const std::vector<std::string>& font_paths);
    bool LoadTrueTypeFont(const std::vector<std::string>& font_paths);
    bool AppendTrueTypeFace(const std::filesystem::path& path);
    void ResetDynamicFontAtlas();
    bool EnsureGlyph(uint32_t codepoint) const;
    const Glyph* EnsureAtlasGlyph(size_t face_index, uint32_t glyph_id) const;
    bool UploadFontTextureIfNeeded();
    bool EnsureBuffers();
    void EnsureFrameVertexBuffer(DynamicBufferSlot& slot);
    void EnsureFrameIndexBuffer(DynamicBufferSlot& slot);
    void ReleaseRendererResources();
    void ResetCachedResources();
    void AddQuad(TextureHandle texture, const UIRect& rect,
                 const Vec2& uv_min, const Vec2& uv_max,
                 const UIColor& color);
    void AddQuad(TextureHandle texture, const std::array<Vec2, 4>& corners,
                 const Vec2& uv_min, const Vec2& uv_max,
                 const UIColor& color);
    void AddConvexPolygon(TextureHandle texture, std::span<const Vec2> points,
                          const UIColor& color);
    TextureHandle ResolveOverlayTexture(TextureHandle texture,
                                        Vec2* uv_min, Vec2* uv_max) const;
    void AddTextGeometry(Vec2 position, std::string_view text,
                         const OverlayTextStyle& style,
                         const UIColor& color, const UIRect* clip);
    void TextClipped(Vec2 position, std::string_view text,
                     const OverlayTextStyle& style, UIAnchor anchor,
                     const UIRect* clip);
    TextMetrics MeasureTextMetrics(
        std::string_view text,
        const OverlayTextStyle& style = {}) const;
    template <typename VisitGlyph>
    Vec2 VisitTextGlyphs(Vec2 origin, std::string_view text, float scale,
                         float line_height, VisitGlyph&& visit_glyph) const;
    float FontBaseHeight() const;
    float ComputeLineHeight(const OverlayTextStyle& style) const;
    Vec2 ResolveAnchoredTextPosition(
        Vec2 position, const TextMetrics& metrics, UIAnchor anchor) const;
    void SubmitRetainedDrawList();
    void SubmitRetainedDrawCommand(const UiDrawCommand& command,
                                   const UIRect& command_rect,
                                   const UIRect& rect, const UIRect* clip);
    Vec2 SnapPixel(Vec2 position) const;
    UIRect SnapRect(const UIRect& rect) const;
    Vec2 ToClipPosition(Vec2 pixel_position) const;
    const Glyph& GetGlyph(uint32_t codepoint) const;

    Renderer* renderer_ = nullptr;
    IRHIDevice* device_ = nullptr;

    Vec2 display_size_ = Vec2(1.0f);
    float dpi_scale_ = 1.0f;

    ShaderModuleHandle vertex_shader_ = INVALID_SHADER_MODULE;
    ShaderModuleHandle fragment_shader_ = INVALID_SHADER_MODULE;
    PipelineHandle pipeline_ = INVALID_PIPELINE;
    std::vector<DynamicBufferSlot> dynamic_buffer_slots_;
    uint32_t current_frame_slot_ = 0;

    std::unique_ptr<IRHITexture> white_texture_;
    std::unique_ptr<IRHITexture> font_texture_;
    std::unique_ptr<IRHISampler> overlay_sampler_;
    TextureHandle white_texture_handle_ = INVALID_TEXTURE;
    TextureHandle font_texture_handle_ = INVALID_TEXTURE;
    Vec2 solid_uv_ = Vec2(0.5f);

    mutable std::unordered_map<uint32_t, Glyph> glyphs_;
    mutable std::unordered_map<uint64_t, Glyph> atlas_glyphs_;
#ifdef _WIN32
    mutable std::unordered_map<std::string, std::optional<ShapedOverlayLine>,
                               TextKeyHash, std::equal_to<>> shaped_lines_;
    mutable size_t shaped_line_cache_bytes_ = 0;
#endif
    mutable std::vector<uint8_t> font_atlas_;
    mutable uint32_t font_atlas_cursor_x_ = 1;
    mutable uint32_t font_atlas_cursor_y_ = 1;
    mutable uint32_t font_atlas_row_height_ = 0;
    mutable bool font_texture_dirty_ = false;
    bool true_type_font_loaded_ = false;
    std::vector<FontFace> font_faces_;
    float font_base_size_ = 32.0f;
    float font_ascent_ = 0.0f;
    float font_descent_ = 0.0f;
    float font_line_gap_ = 0.0f;
    float font_line_height_ = 32.0f;
    std::vector<OverlayGpuVertex> vertices_;
    std::vector<uint32_t> indices_;
    std::vector<OverlayGpuBatch> batches_;
    RuntimeOverlayDrawData draw_data_;
};

}  // namespace leisure
