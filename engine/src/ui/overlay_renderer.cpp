#include "ui/overlay_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

#include <leisure/core/logger.h>
#include <leisure/render/render_graph.h>
#include <leisure/render/renderer_impl.h>
#include <leisure/rhi/rhi_constants.h>
#include <leisure/rhi/rhi_factory.h>

namespace leisure {
namespace {

constexpr uint32_t kGlyphFirst = 32;
constexpr uint32_t kGlyphCount = 96;
constexpr uint32_t kGlyphColumns = 16;
constexpr uint32_t kGlyphRows = 6;
constexpr uint32_t kGlyphCellWidth = 8;
constexpr uint32_t kGlyphCellHeight = 12;
constexpr uint32_t kGlyphAtlasWidth = kGlyphColumns * kGlyphCellWidth;
constexpr uint32_t kGlyphAtlasHeight = kGlyphRows * kGlyphCellHeight;
constexpr float kGlyphBaseHeight = static_cast<float>(kGlyphCellHeight);
constexpr float kGlyphAdvance = 7.0f;
constexpr uint32_t kRoundedRectCornerSegments = 5;
constexpr uint32_t kRoundedRectPointCount =
    (kRoundedRectCornerSegments + 1) * 4;

struct RoundedRectGeometry {
    std::array<Vec2, kRoundedRectPointCount> points{};
    size_t count = 0;
};

std::filesystem::path ResolveShaderDirectory(
    const std::string& shader_directory) {
    const std::filesystem::path current = std::filesystem::current_path();
    std::vector<std::filesystem::path> candidates;
    if (!shader_directory.empty()) {
        candidates.push_back(shader_directory);
    }
    candidates.push_back(current / "engine/shaders");
    candidates.push_back(current / "shaders");
    candidates.push_back(current / "../engine/shaders");
    candidates.push_back(current / "../../engine/shaders");

    for (const auto& candidate : candidates) {
        if (std::filesystem::exists(
                candidate / "ui/overlay.vert.slang")) {
            return candidate;
        }
    }
    return shader_directory.empty() ?
        std::filesystem::path("engine/shaders") :
        std::filesystem::path(shader_directory);
}

std::array<std::string_view, 7> PatternFor(char character) {
    switch (character) {
        case '0': return {" ### ","#   #","#  ##","# # #","##  #","#   #"," ### "};
        case '1': return {"  #  "," ##  ","  #  ","  #  ","  #  ","  #  "," ### "};
        case '2': return {" ### ","#   #","    #","   # ","  #  "," #   ","#####"};
        case '3': return {" ### ","#   #","    #","  ## ","    #","#   #"," ### "};
        case '4': return {"   # ","  ## "," # # ","#  # ","#####","   # ","   # "};
        case '5': return {"#####","#    ","#    ","#### ","    #","#   #"," ### "};
        case '6': return {" ### ","#   #","#    ","#### ","#   #","#   #"," ### "};
        case '7': return {"#####","    #","   # ","  #  "," #   "," #   "," #   "};
        case '8': return {" ### ","#   #","#   #"," ### ","#   #","#   #"," ### "};
        case '9': return {" ### ","#   #","#   #"," ####","    #","#   #"," ### "};
        case 'A': return {" ### ","#   #","#   #","#####","#   #","#   #","#   #"};
        case 'B': return {"#### ","#   #","#   #","#### ","#   #","#   #","#### "};
        case 'C': return {" ### ","#   #","#    ","#    ","#    ","#   #"," ### "};
        case 'D': return {"#### ","#   #","#   #","#   #","#   #","#   #","#### "};
        case 'E': return {"#####","#    ","#    ","#### ","#    ","#    ","#####"};
        case 'F': return {"#####","#    ","#    ","#### ","#    ","#    ","#    "};
        case 'G': return {" ### ","#   #","#    ","# ###","#   #","#   #"," ### "};
        case 'H': return {"#   #","#   #","#   #","#####","#   #","#   #","#   #"};
        case 'I': return {" ### ","  #  ","  #  ","  #  ","  #  ","  #  "," ### "};
        case 'J': return {"  ###","   # ","   # ","   # ","   # ","#  # "," ##  "};
        case 'K': return {"#   #","#  # ","# #  ","##   ","# #  ","#  # ","#   #"};
        case 'L': return {"#    ","#    ","#    ","#    ","#    ","#    ","#####"};
        case 'M': return {"#   #","## ##","# # #","#   #","#   #","#   #","#   #"};
        case 'N': return {"#   #","##  #","##  #","# # #","#  ##","#  ##","#   #"};
        case 'O': return {" ### ","#   #","#   #","#   #","#   #","#   #"," ### "};
        case 'P': return {"#### ","#   #","#   #","#### ","#    ","#    ","#    "};
        case 'Q': return {" ### ","#   #","#   #","#   #","# # #","#  # "," ## #"};
        case 'R': return {"#### ","#   #","#   #","#### ","# #  ","#  # ","#   #"};
        case 'S': return {" ####","#    ","#    "," ### ","    #","    #","#### "};
        case 'T': return {"#####","  #  ","  #  ","  #  ","  #  ","  #  ","  #  "};
        case 'U': return {"#   #","#   #","#   #","#   #","#   #","#   #"," ### "};
        case 'V': return {"#   #","#   #","#   #","#   #"," # # "," # # ","  #  "};
        case 'W': return {"#   #","#   #","#   #","# # #","# # #","## ##","#   #"};
        case 'X': return {"#   #","#   #"," # # ","  #  "," # # ","#   #","#   #"};
        case 'Y': return {"#   #","#   #"," # # ","  #  ","  #  ","  #  ","  #  "};
        case 'Z': return {"#####","    #","   # ","  #  "," #   ","#    ","#####"};
        case '-': return {"     ","     ","     ","#####","     ","     ","     "};
        case '+': return {"     ","  #  ","  #  ","#####","  #  ","  #  ","     "};
        case '/': return {"    #","    #","   # ","  #  "," #   ","#    ","#    "};
        case '.': return {"     ","     ","     ","     ","     "," ##  "," ##  "};
        case ':': return {"     "," ##  "," ##  ","     "," ##  "," ##  ","     "};
        case '%': return {"##  #","## # ","  #  "," #   ","# ## ","#  ##","     "};
        case '#': return {" # # ","#####"," # # "," # # ","#####"," # # ","     "};
        case '?': return {" ### ","#   #","    #","   # ","  #  ","     ","  #  "};
        case '!': return {"  #  ","  #  ","  #  ","  #  ","  #  ","     ","  #  "};
        case '_': return {"     ","     ","     ","     ","     ","     ","#####"};
        case ' ': return {"     ","     ","     ","     ","     ","     ","     "};
        default: return {" ### ","#   #","    #","   # ","  #  ","     ","  #  "};
    }
}

uint64_t NextCapacity(uint64_t size) {
    uint64_t capacity = 256;
    while (capacity < size) {
        capacity *= 2;
    }
    return capacity;
}

RoundedRectGeometry RoundedRectPoints(const UIRect& rect, float radius) {
    RoundedRectGeometry geometry;
    const float width = rect.max.x - rect.min.x;
    const float height = rect.max.y - rect.min.y;
    if (width <= 0.0f || height <= 0.0f) {
        return geometry;
    }

    const float r =
        std::min(std::max(0.0f, radius), std::min(width, height) * 0.5f);
    if (r <= 0.0f) {
        geometry.points[geometry.count++] = rect.min;
        geometry.points[geometry.count++] = Vec2(rect.max.x, rect.min.y);
        geometry.points[geometry.count++] = rect.max;
        geometry.points[geometry.count++] = Vec2(rect.min.x, rect.max.y);
        return geometry;
    }

    constexpr float kHalfPi = 1.5707963267948966f;
    auto append_corner =
        [&](Vec2 center, float start_angle, float end_angle) {
            for (uint32_t i = 0; i <= kRoundedRectCornerSegments; ++i) {
                const float t =
                    static_cast<float>(i) /
                    static_cast<float>(kRoundedRectCornerSegments);
                const float angle =
                    start_angle + (end_angle - start_angle) * t;
                geometry.points[geometry.count++] =
                    center + Vec2(std::cos(angle), std::sin(angle)) * r;
            }
        };

    append_corner(
        Vec2(rect.max.x - r, rect.min.y + r), -kHalfPi, 0.0f);
    append_corner(
        Vec2(rect.max.x - r, rect.max.y - r), 0.0f, kHalfPi);
    append_corner(
        Vec2(rect.min.x + r, rect.max.y - r), kHalfPi, kHalfPi * 2.0f);
    append_corner(
        Vec2(rect.min.x + r, rect.min.y + r),
        kHalfPi * 2.0f, kHalfPi * 3.0f);
    return geometry;
}

}  // namespace

bool OverlayRenderer::Initialize(
    IRenderer* renderer, IRHIDevice* device,
    const std::string& shader_directory) {
    Cleanup();
    renderer_ = renderer;
    renderer_impl_ = dynamic_cast<Renderer*>(renderer);
    device_ = device;
    if (!renderer_ || !renderer_impl_ || !device_) {
        LOG_ERROR("Invalid dependencies for Runtime Overlay UI");
        Cleanup();
        return false;
    }

    const std::filesystem::path resolved_shader_directory =
        ResolveShaderDirectory(shader_directory);
    if (!CreatePipeline(resolved_shader_directory) ||
        !CreateBuiltinTextures()) {
        LOG_ERROR("Failed to initialize Runtime Overlay UI");
        Cleanup();
        return false;
    }
    return true;
}

void OverlayRenderer::Cleanup() {
    if (renderer_) {
        if (vertex_buffer_ != INVALID_BUFFER) {
            renderer_->DestroyBuffer(vertex_buffer_);
        }
        if (index_buffer_ != INVALID_BUFFER) {
            renderer_->DestroyBuffer(index_buffer_);
        }
        if (pipeline_ != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(pipeline_);
        }
        if (vertex_shader_ != INVALID_SHADER) {
            renderer_->DestroyShader(vertex_shader_);
        }
        if (fragment_shader_ != INVALID_SHADER) {
            renderer_->DestroyShader(fragment_shader_);
        }
        if (white_texture_handle_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(white_texture_handle_);
        }
        if (font_texture_handle_ != INVALID_TEXTURE) {
            renderer_->DestroyTexture(font_texture_handle_);
        }
    }

    vertex_buffer_ = INVALID_BUFFER;
    index_buffer_ = INVALID_BUFFER;
    pipeline_ = INVALID_PIPELINE;
    vertex_shader_ = INVALID_SHADER;
    fragment_shader_ = INVALID_SHADER;
    white_texture_handle_ = INVALID_TEXTURE;
    font_texture_handle_ = INVALID_TEXTURE;
    vertex_buffer_capacity_ = 0;
    index_buffer_capacity_ = 0;
    vertices_.clear();
    indices_.clear();
    batches_.clear();
    draw_data_ = {};
    white_texture_.reset();
    font_texture_.reset();
    overlay_sampler_.reset();
    renderer_ = nullptr;
    renderer_impl_ = nullptr;
    device_ = nullptr;
}

void OverlayRenderer::BeginFrame(
    uint32_t width, uint32_t height, float dpi_scale) {
    display_size_ = Vec2(
        static_cast<float>(std::max(1u, width)),
        static_cast<float>(std::max(1u, height)));
    dpi_scale_ = std::max(0.01f, dpi_scale);
    vertices_.clear();
    indices_.clear();
    batches_.clear();
    draw_data_.batches.clear();
}

void OverlayRenderer::AddRenderGraphPass(
    RenderGraph& graph, uint32_t image_index) {
    if (!HasDrawCommands() || !EnsureBuffers()) {
        return;
    }

    std::vector<TextureHandle> reads;
    std::unordered_set<TextureHandle> seen;
    auto add_read = [&](TextureHandle texture) {
        if (texture != INVALID_TEXTURE && seen.insert(texture).second) {
            reads.push_back(texture);
        }
    };
    add_read(white_texture_handle_);
    add_read(font_texture_handle_);
    for (const OverlayGpuBatch& batch : batches_) {
        add_read(batch.texture);
    }

    graph.AddPass(
        "Runtime Overlay UI",
        [reads = std::move(reads)](RenderGraphPassBuilder& builder) {
            for (TextureHandle texture : reads) {
                builder.ReadTexture(texture);
            }
            builder.WriteBackbuffer();
        },
        [this, image_index](const RenderGraphContext& context) {
            return renderer_impl_->RenderRuntimeOverlay(
                context.command_buffer, image_index, draw_data_);
        });
}

WorldToScreenResult OverlayRenderer::WorldToScreen(
    const Vec3& world_position, const FrameParams& frame,
    const RenderViewport& viewport) const {
    const Vec4 clip = frame.view_proj * Vec4(world_position, 1.0f);
    if (clip.w <= 0.00001f) {
        return {};
    }

    const Vec3 ndc = Vec3(clip) / clip.w;
    const bool inside =
        ndc.x >= -1.0f && ndc.x <= 1.0f &&
        ndc.y >= -1.0f && ndc.y <= 1.0f &&
        ndc.z >= 0.0f && ndc.z <= 1.0f;

    const float viewport_x = viewport.x * display_size_.x;
    const float viewport_y = viewport.y * display_size_.y;
    const float viewport_width = viewport.width * display_size_.x;
    const float viewport_height = viewport.height * display_size_.y;
    const float x = viewport_x + (ndc.x * 0.5f + 0.5f) * viewport_width;
    const float y =
        viewport_y + (1.0f - (ndc.y * 0.5f + 0.5f)) * viewport_height;

    return {
        .position = Vec2(x, y),
        .depth = ndc.z,
        .visible = inside,
    };
}

void OverlayRenderer::RectFilled(
    const UIRect& rect, const UIColor& color, float radius) {
    if (radius > 0.0f) {
        const RoundedRectGeometry geometry =
            RoundedRectPoints(rect, radius);
        AddConvexPolygon(
            white_texture_handle_,
            std::span<const Vec2>(geometry.points.data(), geometry.count),
            color);
        return;
    }

    AddQuad(
        white_texture_handle_, rect, Vec2(0.0f), Vec2(1.0f), color);
}

void OverlayRenderer::RectOutline(
    const UIRect& rect, const UIColor& color,
    float thickness, float radius) {
    const float t = std::max(1.0f, thickness);
    if (radius > 0.0f) {
        const RoundedRectGeometry geometry =
            RoundedRectPoints(rect, radius);
        if (geometry.count < 2) {
            return;
        }
        for (size_t i = 0; i < geometry.count; ++i) {
            Line(
                geometry.points[i],
                geometry.points[(i + 1) % geometry.count], color, t);
        }
        return;
    }

    RectFilled({rect.min, Vec2(rect.max.x, rect.min.y + t)}, color);
    RectFilled({Vec2(rect.min.x, rect.max.y - t), rect.max}, color);
    RectFilled({rect.min, Vec2(rect.min.x + t, rect.max.y)}, color);
    RectFilled({Vec2(rect.max.x - t, rect.min.y), rect.max}, color);
}

void OverlayRenderer::Line(
    Vec2 start, Vec2 end, const UIColor& color, float thickness) {
    if (color.a <= 0.0f || thickness <= 0.0f) {
        return;
    }

    const Vec2 delta = end - start;
    const float length = Length(delta);
    if (length <= 0.0001f) {
        return;
    }

    const Vec2 normal =
        Vec2(-delta.y, delta.x) * (thickness * 0.5f / length);
    AddQuad(
        white_texture_handle_,
        {start + normal, end + normal, end - normal, start - normal},
        Vec2(0.0f), Vec2(1.0f), color);
}

void OverlayRenderer::Image(
    TextureHandle texture, const UIRect& rect, const UIColor& tint) {
    if (texture == INVALID_TEXTURE || texture == BACKBUFFER_TEXTURE) {
        return;
    }
    AddQuad(texture, rect, Vec2(0.0f), Vec2(1.0f), tint);
}

void OverlayRenderer::Text(
    Vec2 position, std::string_view text,
    const OverlayTextStyle& style, UIAnchor anchor) {
    if (text.empty()) {
        return;
    }
    const Vec2 size = MeasureText(text, style);
    switch (anchor) {
        case UIAnchor::TopCenter:
            position.x -= size.x * 0.5f;
            break;
        case UIAnchor::TopRight:
            position.x -= size.x;
            break;
        case UIAnchor::Center:
            position -= size * 0.5f;
            break;
        case UIAnchor::BottomLeft:
            position.y -= size.y;
            break;
        case UIAnchor::BottomCenter:
            position.x -= size.x * 0.5f;
            position.y -= size.y;
            break;
        case UIAnchor::BottomRight:
            position.x -= size.x;
            position.y -= size.y;
            break;
        case UIAnchor::TopLeft:
        default:
            break;
    }

    if (style.outline_width > 0.0f && style.outline_color.a > 0.0f) {
        const float o = style.outline_width;
        const Vec2 offsets[] = {
            Vec2(-o, -o), Vec2(0.0f, -o), Vec2(o, -o),
            Vec2(-o, 0.0f), Vec2(o, 0.0f),
            Vec2(-o, o), Vec2(0.0f, o), Vec2(o, o),
        };
        for (const Vec2& offset : offsets) {
            AddTextGeometry(position + offset, text, style,
                            style.outline_color);
        }
    }
    AddTextGeometry(position, text, style, style.color);
}

Vec2 OverlayRenderer::MeasureText(
    std::string_view text, const OverlayTextStyle& style) const {
    const float size = std::max(1.0f, style.size * dpi_scale_);
    const float scale = size / kGlyphBaseHeight;
    const float line_height = size;
    float line_width = 0.0f;
    float max_width = 0.0f;
    float total_height = line_height;

    for (char c : text) {
        if (c == '\n') {
            max_width = std::max(max_width, line_width);
            line_width = 0.0f;
            total_height += line_height;
            continue;
        }
        line_width += GetGlyph(c).advance * scale;
    }
    max_width = std::max(max_width, line_width);
    return Vec2(max_width, total_height);
}

bool OverlayRenderer::CreatePipeline(
    const std::filesystem::path& shader_directory) {
    const std::filesystem::path vertex_path =
        shader_directory / "ui/overlay.vert.slang";
    const std::filesystem::path fragment_path =
        shader_directory / "ui/overlay.frag.slang";
    vertex_shader_ = renderer_->LoadShader(vertex_path.string(), "main");
    fragment_shader_ = renderer_->LoadShader(fragment_path.string(), "main");
    if (vertex_shader_ == INVALID_SHADER ||
        fragment_shader_ == INVALID_SHADER) {
        return false;
    }

    GraphicsPipelineDesc desc;
    desc.vertex_shader = vertex_shader_;
    desc.fragment_shader = fragment_shader_;
    desc.cull_mode = CullMode::None;
    desc.depth_test_enable = false;
    desc.depth_write_enable = false;
    desc.blend_enable = true;
    desc.source_color_blend_factor = BlendFactor::SourceAlpha;
    desc.destination_color_blend_factor = BlendFactor::OneMinusSourceAlpha;
    desc.source_alpha_blend_factor = BlendFactor::One;
    desc.destination_alpha_blend_factor = BlendFactor::OneMinusSourceAlpha;
    desc.vertex_bindings.push_back({
        .binding = 0,
        .stride = sizeof(OverlayGpuVertex),
        .input_rate = InputRate::Vertex,
    });
    desc.vertex_attributes = {
        {
            .location = 0,
            .binding = 0,
            .offset = offsetof(OverlayGpuVertex, position),
            .format = Format::R32G32_SFLOAT,
        },
        {
            .location = 1,
            .binding = 0,
            .offset = offsetof(OverlayGpuVertex, uv),
            .format = Format::R32G32_SFLOAT,
        },
        {
            .location = 2,
            .binding = 0,
            .offset = offsetof(OverlayGpuVertex, color),
            .format = Format::R32G32B32A32_SFLOAT,
        },
        {
            .location = 3,
            .binding = 0,
            .offset = offsetof(OverlayGpuVertex, params),
            .format = Format::R32G32B32A32_SFLOAT,
        },
    };
    pipeline_ = renderer_->CreateGraphicsPipeline(desc);
    return pipeline_ != INVALID_PIPELINE;
}

bool OverlayRenderer::CreateBuiltinTextures() {
    const uint8_t white_pixel[4] = {255, 255, 255, 255};
    white_texture_ = CreateRHITexture(
        device_, 1, 1, RHITextureFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled, white_pixel);

    std::vector<uint8_t> atlas(
        kGlyphAtlasWidth * kGlyphAtlasHeight * 4, 0);
    for (uint32_t glyph_index = 0; glyph_index < kGlyphCount; ++glyph_index) {
        const char character =
            static_cast<char>(kGlyphFirst + glyph_index);
        const char normalized =
            character >= 'a' && character <= 'z' ?
                static_cast<char>(character - 'a' + 'A') : character;
        const auto pattern = PatternFor(normalized);
        const uint32_t glyph_column = glyph_index % kGlyphColumns;
        const uint32_t glyph_row = glyph_index / kGlyphColumns;
        const uint32_t origin_x = glyph_column * kGlyphCellWidth + 1;
        const uint32_t origin_y = glyph_row * kGlyphCellHeight + 2;
        for (uint32_t y = 0; y < pattern.size(); ++y) {
            for (uint32_t x = 0; x < pattern[y].size(); ++x) {
                if (pattern[y][x] == ' ') {
                    continue;
                }
                const uint32_t pixel_x = origin_x + x;
                const uint32_t pixel_y = origin_y + y;
                const uint32_t offset =
                    (pixel_y * kGlyphAtlasWidth + pixel_x) * 4;
                atlas[offset + 0] = 255;
                atlas[offset + 1] = 255;
                atlas[offset + 2] = 255;
                atlas[offset + 3] = 255;
            }
        }

        const float u0 =
            static_cast<float>(glyph_column * kGlyphCellWidth) /
            static_cast<float>(kGlyphAtlasWidth);
        const float v0 =
            static_cast<float>(glyph_row * kGlyphCellHeight) /
            static_cast<float>(kGlyphAtlasHeight);
        const float u1 =
            static_cast<float>((glyph_column + 1) * kGlyphCellWidth) /
            static_cast<float>(kGlyphAtlasWidth);
        const float v1 =
            static_cast<float>((glyph_row + 1) * kGlyphCellHeight) /
            static_cast<float>(kGlyphAtlasHeight);
        glyphs_[glyph_index] = {
            .uv_min = Vec2(u0, v0),
            .uv_max = Vec2(u1, v1),
            .advance = character == ' ' ? 4.0f : kGlyphAdvance,
        };
    }

    font_texture_ = CreateRHITexture(
        device_, kGlyphAtlasWidth, kGlyphAtlasHeight,
        RHITextureFormat::R8G8B8A8_UNORM, RHITextureUsage::Sampled,
        atlas.data());

    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter = RHISamplerFilter::Nearest;
    sampler_desc.mag_filter = RHISamplerFilter::Nearest;
    sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.max_lod = 1.0f;
    overlay_sampler_ = CreateRHISampler(device_, sampler_desc);

    if (!white_texture_ || !font_texture_ || !overlay_sampler_) {
        return false;
    }

    white_texture_handle_ =
        renderer_->RegisterTexture(
            white_texture_.get(), overlay_sampler_.get());
    font_texture_handle_ =
        renderer_->RegisterTexture(
            font_texture_.get(), overlay_sampler_.get());
    return white_texture_handle_ != INVALID_TEXTURE &&
        font_texture_handle_ != INVALID_TEXTURE;
}

bool OverlayRenderer::EnsureBuffers() {
    if (vertices_.empty() || indices_.empty() || !renderer_) {
        return false;
    }

    const size_t vertex_size =
        vertices_.size() * sizeof(OverlayGpuVertex);
    const size_t index_size = indices_.size() * sizeof(uint32_t);

    if (vertex_size > vertex_buffer_capacity_) {
        if (vertex_buffer_ != INVALID_BUFFER) {
            renderer_->DestroyBuffer(vertex_buffer_);
        }
        vertex_buffer_capacity_ =
            static_cast<size_t>(NextCapacity(vertex_size));
        vertex_buffer_ = renderer_->CreateBuffer(
            vertex_buffer_capacity_, RHIBufferUsage::Vertex,
            vertices_.data());
    } else {
        renderer_->UpdateBuffer(
            vertex_buffer_, vertices_.data(), vertex_size);
    }

    if (index_size > index_buffer_capacity_) {
        if (index_buffer_ != INVALID_BUFFER) {
            renderer_->DestroyBuffer(index_buffer_);
        }
        index_buffer_capacity_ =
            static_cast<size_t>(NextCapacity(index_size));
        index_buffer_ = renderer_->CreateBuffer(
            index_buffer_capacity_, RHIBufferUsage::Index,
            indices_.data());
    } else {
        renderer_->UpdateBuffer(
            index_buffer_, indices_.data(), index_size);
    }

    if (vertex_buffer_ == INVALID_BUFFER || index_buffer_ == INVALID_BUFFER) {
        return false;
    }

    draw_data_.pipeline = pipeline_;
    draw_data_.vertex_buffer = vertex_buffer_;
    draw_data_.index_buffer = index_buffer_;
    draw_data_.vertex_count = static_cast<uint32_t>(vertices_.size());
    draw_data_.index_count = static_cast<uint32_t>(indices_.size());
    draw_data_.fallback_texture = white_texture_handle_;
    draw_data_.batches = batches_;
    return true;
}

void OverlayRenderer::AddQuad(
    TextureHandle texture, const UIRect& rect,
    const Vec2& uv_min, const Vec2& uv_max, const UIColor& color) {
    if (color.a <= 0.0f || rect.max.x <= rect.min.x ||
        rect.max.y <= rect.min.y) {
        return;
    }

    AddQuad(
        texture,
        {rect.min, Vec2(rect.max.x, rect.min.y), rect.max,
         Vec2(rect.min.x, rect.max.y)},
        uv_min, uv_max, color);
}

void OverlayRenderer::AddQuad(
    TextureHandle texture, const std::array<Vec2, 4>& corners,
    const Vec2& uv_min, const Vec2& uv_max, const UIColor& color) {
    if (color.a <= 0.0f) {
        return;
    }
    if (texture == INVALID_TEXTURE) {
        texture = white_texture_handle_;
    }

    const uint32_t first_vertex =
        static_cast<uint32_t>(vertices_.size());
    const uint32_t first_index =
        static_cast<uint32_t>(indices_.size());
    const Vec4 vertex_color = color.ToVec4();
    vertices_.push_back({
        .position = ToClipPosition(corners[0]),
        .uv = uv_min,
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[1]),
        .uv = Vec2(uv_max.x, uv_min.y),
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[2]),
        .uv = uv_max,
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[3]),
        .uv = Vec2(uv_min.x, uv_max.y),
        .color = vertex_color,
    });

    indices_.push_back(first_vertex + 0);
    indices_.push_back(first_vertex + 1);
    indices_.push_back(first_vertex + 2);
    indices_.push_back(first_vertex + 0);
    indices_.push_back(first_vertex + 2);
    indices_.push_back(first_vertex + 3);

    if (!batches_.empty() && batches_.back().texture == texture) {
        batches_.back().index_count += 6;
    } else {
        batches_.push_back({
            .texture = texture,
            .first_index = first_index,
            .index_count = 6,
        });
    }
}

void OverlayRenderer::AddConvexPolygon(
    TextureHandle texture, std::span<const Vec2> points,
    const UIColor& color) {
    if (color.a <= 0.0f || points.size() < 3) {
        return;
    }
    if (texture == INVALID_TEXTURE) {
        texture = white_texture_handle_;
    }

    const uint32_t first_vertex =
        static_cast<uint32_t>(vertices_.size());
    const uint32_t first_index =
        static_cast<uint32_t>(indices_.size());
    const Vec4 vertex_color = color.ToVec4();
    for (const Vec2& point : points) {
        vertices_.push_back({
            .position = ToClipPosition(point),
            .uv = Vec2(0.5f),
            .color = vertex_color,
        });
    }

    for (uint32_t i = 1; i + 1 < points.size(); ++i) {
        indices_.push_back(first_vertex);
        indices_.push_back(first_vertex + i);
        indices_.push_back(first_vertex + i + 1);
    }

    const uint32_t index_count =
        static_cast<uint32_t>((points.size() - 2) * 3);
    if (!batches_.empty() && batches_.back().texture == texture) {
        batches_.back().index_count += index_count;
    } else {
        batches_.push_back({
            .texture = texture,
            .first_index = first_index,
            .index_count = index_count,
        });
    }
}

void OverlayRenderer::AddTextGeometry(
    Vec2 position, std::string_view text,
    const OverlayTextStyle& style, const UIColor& color) {
    const float size = std::max(1.0f, style.size * dpi_scale_);
    const float scale = size / kGlyphBaseHeight;
    const float line_height = size;
    const Vec2 origin = position;
    Vec2 cursor = origin;

    for (char c : text) {
        if (c == '\n') {
            cursor.x = origin.x;
            cursor.y += line_height;
            continue;
        }
        const Glyph glyph = GetGlyph(c);
        if (c != ' ') {
            const Vec2 glyph_size(
                static_cast<float>(kGlyphCellWidth) * scale,
                static_cast<float>(kGlyphCellHeight) * scale);
            const UIRect glyph_rect = {cursor, cursor + glyph_size};
            AddQuad(
                font_texture_handle_, glyph_rect,
                glyph.uv_min, glyph.uv_max, color);
        }
        cursor.x += glyph.advance * scale;
    }
}

Vec2 OverlayRenderer::ToClipPosition(Vec2 pixel_position) const {
    const float width = std::max(1.0f, display_size_.x);
    const float height = std::max(1.0f, display_size_.y);
    return Vec2(
        pixel_position.x / width * 2.0f - 1.0f,
        1.0f - pixel_position.y / height * 2.0f);
}

OverlayRenderer::Glyph OverlayRenderer::GetGlyph(char character) const {
    unsigned char value = static_cast<unsigned char>(character);
    if (value >= 'a' && value <= 'z') {
        value = static_cast<unsigned char>(value - 'a' + 'A');
    }
    if (value < kGlyphFirst || value >= kGlyphFirst + kGlyphCount) {
        value = '?';
    }
    return glyphs_[value - kGlyphFirst];
}

}  // namespace leisure
