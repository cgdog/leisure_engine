#include "ui/overlay_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <unordered_set>

#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>

#include <leisure/core/logger.h>
#include <leisure/input/input_system.h>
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
constexpr uint32_t kDynamicFontAtlasWidth = 2048;
constexpr uint32_t kDynamicFontAtlasHeight = 2048;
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

std::vector<std::filesystem::path> DefaultUIFontCandidates() {
    return {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    };
}

std::filesystem::path ResolveUIFontPath(
    const std::vector<std::string>& configured_paths) {
    std::vector<std::filesystem::path> candidates;
    for (const std::string& path : configured_paths) {
        if (!path.empty()) {
            candidates.emplace_back(path);
        }
    }
    const auto defaults = DefaultUIFontCandidates();
    candidates.insert(candidates.end(), defaults.begin(), defaults.end());

    for (const std::filesystem::path& candidate : candidates) {
        std::error_code error;
        if (std::filesystem::exists(candidate, error) &&
            std::filesystem::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    return {};
}

bool ReadBinaryFile(
    const std::filesystem::path& path, std::vector<uint8_t>* out_data) {
    if (!out_data) return false;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    stream.seekg(0, std::ios::end);
    const std::streamoff size = stream.tellg();
    if (size <= 0) return false;
    stream.seekg(0, std::ios::beg);
    out_data->resize(static_cast<size_t>(size));
    stream.read(reinterpret_cast<char*>(out_data->data()), size);
    return stream.good();
}

Vec2 ResolveTextPointForRect(const UIRect& rect, UIAnchor anchor) {
    switch (anchor) {
        case UIAnchor::TopCenter:
            return Vec2((rect.min.x + rect.max.x) * 0.5f, rect.min.y);
        case UIAnchor::TopRight:
            return Vec2(rect.max.x, rect.min.y);
        case UIAnchor::CenterLeft:
            return Vec2(rect.min.x, (rect.min.y + rect.max.y) * 0.5f);
        case UIAnchor::Center:
            return (rect.min + rect.max) * 0.5f;
        case UIAnchor::CenterRight:
            return Vec2(rect.max.x, (rect.min.y + rect.max.y) * 0.5f);
        case UIAnchor::BottomLeft:
            return Vec2(rect.min.x, rect.max.y);
        case UIAnchor::BottomCenter:
            return Vec2((rect.min.x + rect.max.x) * 0.5f, rect.max.y);
        case UIAnchor::BottomRight:
            return rect.max;
        case UIAnchor::TopLeft:
        default:
            return rect.min;
    }
}

bool IntersectRect(const UIRect& lhs, const UIRect& rhs, UIRect* out) {
    UIRect result{
        Max(lhs.min, rhs.min),
        Min(lhs.max, rhs.max),
    };
    if (result.max.x <= result.min.x || result.max.y <= result.min.y) {
        return false;
    }
    if (out) {
        *out = result;
    }
    return true;
}

UIRect AdjustUvForClip(
    const UIRect& original_rect, const UIRect& clipped_rect,
    const UIRect& original_uv) {
    const Vec2 rect_size = original_rect.max - original_rect.min;
    const Vec2 uv_size = original_uv.max - original_uv.min;
    const float left_t = rect_size.x <= 0.0f ?
        0.0f : (clipped_rect.min.x - original_rect.min.x) / rect_size.x;
    const float right_t = rect_size.x <= 0.0f ?
        1.0f : (clipped_rect.max.x - original_rect.min.x) / rect_size.x;
    const float top_t = rect_size.y <= 0.0f ?
        0.0f : (clipped_rect.min.y - original_rect.min.y) / rect_size.y;
    const float bottom_t = rect_size.y <= 0.0f ?
        1.0f : (clipped_rect.max.y - original_rect.min.y) / rect_size.y;
    return {
        original_uv.min + Vec2(uv_size.x * left_t, uv_size.y * top_t),
        original_uv.min + Vec2(uv_size.x * right_t, uv_size.y * bottom_t),
    };
}

UiInputFrame BuildOverlayInputFrame(
    InputSystem* input_system, float dpi_scale) {
    UiInputFrame frame;
    if (!input_system) {
        return frame;
    }

    dpi_scale = std::max(0.01f, dpi_scale);
    const IMouseDevice* mouse = input_system->GetMouse();
    if (mouse) {
        const Vec2 position = mouse->GetPosition() * dpi_scale;
        const Vec2 delta = mouse->GetDelta() * dpi_scale;
        frame.pointer_events.push_back(UiPointerEvent{
            .type = UiPointerEventType::Move,
            .position = position,
            .delta = delta,
        });

        for (uint8_t button_index = 0;
             button_index < static_cast<uint8_t>(MouseButton::Count);
             ++button_index) {
            const MouseButton button =
                static_cast<MouseButton>(button_index);
            if (mouse->WasButtonPressedThisFrame(button)) {
                frame.pointer_events.push_back(UiPointerEvent{
                    .type = UiPointerEventType::Down,
                    .position = position,
                    .button = button,
                });
            }
            if (mouse->WasButtonReleasedThisFrame(button)) {
                frame.pointer_events.push_back(UiPointerEvent{
                    .type = UiPointerEventType::Up,
                    .position = position,
                    .button = button,
                });
            }
        }

        const Vec2 scroll = mouse->GetScrollDelta();
        if (std::abs(scroll.x) > 0.0001f ||
            std::abs(scroll.y) > 0.0001f) {
            frame.pointer_events.push_back(UiPointerEvent{
                .type = UiPointerEventType::Wheel,
                .position = position,
                .delta = scroll,
                .wheel_delta = scroll.y,
            });
        }
    }

    const IKeyboardDevice* keyboard = input_system->GetKeyboard();
    if (keyboard) {
        for (uint16_t key_index = 0;
             key_index < static_cast<uint16_t>(KeyCode::Count);
             ++key_index) {
            const KeyCode key = static_cast<KeyCode>(key_index);
            if (keyboard->WasKeyPressedThisFrame(key)) {
                frame.key_events.push_back(UiKeyEvent{
                    .type = UiKeyEventType::Down,
                    .key = key,
                    .modifiers = keyboard->GetPressedModifiersThisFrame(key),
                });
            }
            if (keyboard->WasKeyReleasedThisFrame(key)) {
                frame.key_events.push_back(UiKeyEvent{
                    .type = UiKeyEventType::Up,
                    .key = key,
                    .modifiers = keyboard->GetReleasedModifiersThisFrame(key),
                });
            }
        }
    }

    frame.text_events = input_system->ConsumeTextInput();
    for (const TextCompositionEvent& event :
         input_system->ConsumeTextComposition()) {
        UiTextCompositionEventType type =
            UiTextCompositionEventType::Update;
        switch (event.type) {
            case TextCompositionEventType::Update:
                type = UiTextCompositionEventType::Update;
                break;
            case TextCompositionEventType::Commit:
                type = UiTextCompositionEventType::Commit;
                break;
            case TextCompositionEventType::Cancel:
                type = UiTextCompositionEventType::Cancel;
                break;
        }
        frame.text_composition_events.push_back(UiTextCompositionEvent{
            .type = type,
            .utf8 = event.utf8,
        });
    }
    return frame;
}

uint32_t NextCodepoint(std::string_view text, size_t* index) {
    if (!index || *index >= text.size()) {
        return 0;
    }

    const unsigned char first =
        static_cast<unsigned char>(text[(*index)++]);
    if (first < 0x80) {
        return first;
    }

    uint32_t codepoint = 0;
    int continuation_count = 0;
    if ((first & 0xE0) == 0xC0) {
        codepoint = first & 0x1F;
        continuation_count = 1;
    } else if ((first & 0xF0) == 0xE0) {
        codepoint = first & 0x0F;
        continuation_count = 2;
    } else if ((first & 0xF8) == 0xF0) {
        codepoint = first & 0x07;
        continuation_count = 3;
    } else {
        return '?';
    }

    for (int i = 0; i < continuation_count; ++i) {
        if (*index >= text.size()) {
            return '?';
        }
        const unsigned char next =
            static_cast<unsigned char>(text[(*index)++]);
        if ((next & 0xC0) != 0x80) {
            return '?';
        }
        codepoint = (codepoint << 6) | (next & 0x3F);
    }
    return codepoint;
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
    const std::string& shader_directory,
    const std::vector<std::string>& font_paths) {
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
        !CreateBuiltinTextures(font_paths)) {
        LOG_ERROR("Failed to initialize Runtime Overlay UI");
        Cleanup();
        return false;
    }
    Retained().SetTextMeasureCallbacks(
        [this](std::string_view text, const OverlayTextStyle& style) {
            return MeasureText(text, style);
        },
        [this](const OverlayTextStyle& style) {
            return MeasureLineHeight(style);
        });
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
    solid_uv_ = Vec2(0.5f);
    vertex_buffer_capacity_ = 0;
    index_buffer_capacity_ = 0;
    vertices_.clear();
    indices_.clear();
    batches_.clear();
    draw_data_ = {};
    white_texture_.reset();
    font_texture_.reset();
    overlay_sampler_.reset();
    glyphs_.clear();
    font_atlas_.clear();
    font_atlas_cursor_x_ = 1;
    font_atlas_cursor_y_ = 1;
    font_atlas_row_height_ = 0;
    font_texture_dirty_ = false;
    true_type_font_loaded_ = false;
    font_data_.clear();
    delete font_info_;
    font_info_ = nullptr;
    font_scale_ = 1.0f;
    font_ascent_ = 0.0f;
    font_descent_ = 0.0f;
    font_line_gap_ = 0.0f;
    font_line_height_ = font_base_size_;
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
    BeginRetainedFrame(display_size_, dpi_scale_);
}

void OverlayRenderer::BuildRetainedOverlay(
    InputSystem* input_system, float dt) {
    ProcessRetainedInput(BuildOverlayInputFrame(input_system, dpi_scale_));
    BuildRetainedDrawList(dt);
    SubmitRetainedDrawList();
}

void OverlayRenderer::AddRenderGraphPass(
    RenderGraph& graph, uint32_t image_index) {
    if (!HasDrawCommands()) {
        return;
    }

    const TextureHandle previous_font_texture = font_texture_handle_;
    if (font_texture_dirty_ && !UploadFontTextureIfNeeded()) {
        return;
    }
    if (font_texture_handle_ != previous_font_texture) {
        for (OverlayGpuBatch& batch : batches_) {
            if (batch.texture == previous_font_texture) {
                batch.texture = font_texture_handle_;
            }
        }
    }

    if (!EnsureBuffers()) {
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
            builder.WriteBackbuffer(RenderGraphAttachmentOps::LoadStore());
        },
        [this, image_index](const RenderGraphContext& context) {
            return renderer_impl_->RenderRuntimeOverlay(
                context.command_buffer, image_index, draw_data_,
                context.GetAttachmentOps(
                    RenderGraphResource::Backbuffer(),
                    RenderGraphTextureAccess::ColorAttachment,
                    RenderGraphAttachmentOps::LoadStore()));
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
    const UIRect snapped_rect = SnapRect(rect);
    if (radius > 0.0f) {
        const RoundedRectGeometry geometry =
            RoundedRectPoints(snapped_rect, radius);
        AddConvexPolygon(
            white_texture_handle_,
            std::span<const Vec2>(geometry.points.data(), geometry.count),
            color);
        return;
    }

    AddQuad(
        white_texture_handle_, snapped_rect, Vec2(0.0f), Vec2(1.0f), color);
}

void OverlayRenderer::RectOutline(
    const UIRect& rect, const UIColor& color,
    float thickness, float radius) {
    const float t = std::max(1.0f, thickness);
    const UIRect snapped_rect = SnapRect(rect);
    if (radius > 0.0f) {
        const RoundedRectGeometry geometry =
            RoundedRectPoints(snapped_rect, radius);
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

    RectFilled({snapped_rect.min,
                Vec2(snapped_rect.max.x, snapped_rect.min.y + t)}, color);
    RectFilled({Vec2(snapped_rect.min.x, snapped_rect.max.y - t),
                snapped_rect.max}, color);
    RectFilled({snapped_rect.min,
                Vec2(snapped_rect.min.x + t, snapped_rect.max.y)}, color);
    RectFilled({Vec2(snapped_rect.max.x - t, snapped_rect.min.y),
                snapped_rect.max}, color);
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

    start = SnapPixel(start);
    end = SnapPixel(end);
    const Vec2 snapped_delta = end - start;
    const float snapped_length = Length(snapped_delta);
    if (snapped_length <= 0.0001f) {
        return;
    }

    const Vec2 normal =
        Vec2(-snapped_delta.y, snapped_delta.x) *
        (thickness * 0.5f / snapped_length);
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
    AddQuad(texture, SnapRect(rect), Vec2(0.0f), Vec2(1.0f), tint);
}

void OverlayRenderer::Text(
    Vec2 position, std::string_view text,
    const OverlayTextStyle& style, UIAnchor anchor) {
    if (text.empty()) {
        return;
    }
    const TextMetrics metrics = MeasureTextMetrics(text, style);
    position = SnapPixel(
        ResolveAnchoredTextPosition(position, metrics, anchor));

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
    const TextMetrics metrics = MeasureTextMetrics(text, style);
    Vec2 visible_size = metrics.visible_max - metrics.visible_min;
    visible_size.x = std::max(0.0f, visible_size.x);
    visible_size.y = std::max(0.0f, visible_size.y);
    return Vec2(metrics.layout_size.x, std::max(1.0f, visible_size.y));
}

float OverlayRenderer::MeasureLineHeight(
    const OverlayTextStyle& style) const {
    return ComputeLineHeight(style);
}

OverlayRenderer::TextMetrics OverlayRenderer::MeasureTextMetrics(
    std::string_view text, const OverlayTextStyle& style) const {
    const float size = std::max(1.0f, style.size);
    const float base_height =
        true_type_font_loaded_ ? font_base_size_ : kGlyphBaseHeight;
    const float scale = size / base_height;
    const float line_height = ComputeLineHeight(style);
    float line_width = 0.0f;
    float max_width = 0.0f;
    float total_height = line_height;
    float line_y = 0.0f;
    TextMetrics metrics;
    metrics.visible_min = Vec2(
        std::numeric_limits<float>::max(),
        std::numeric_limits<float>::max());
    metrics.visible_max = Vec2(
        std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest());

    size_t index = 0;
    while (index < text.size()) {
        const uint32_t codepoint = NextCodepoint(text, &index);
        if (codepoint == '\n') {
            max_width = std::max(max_width, line_width);
            line_width = 0.0f;
            total_height += line_height;
            line_y += line_height;
            continue;
        }
        EnsureGlyph(codepoint);
        const Glyph& glyph = GetGlyph(codepoint);
        if (glyph.visible) {
            const Vec2 glyph_min =
                Vec2(line_width, line_y) + glyph.offset * scale;
            const Vec2 glyph_max = glyph_min + glyph.size * scale;
            metrics.visible_min = Min(metrics.visible_min, glyph_min);
            metrics.visible_max = Max(metrics.visible_max, glyph_max);
            metrics.has_visible = true;
        }
        line_width += glyph.advance * scale;
    }
    max_width = std::max(max_width, line_width);
    metrics.layout_size = Vec2(max_width, total_height);
    if (!metrics.has_visible) {
        metrics.visible_min = Vec2(0.0f);
        metrics.visible_max = metrics.layout_size;
    }
    return metrics;
}

float OverlayRenderer::ComputeLineHeight(
    const OverlayTextStyle& style) const {
    const float size = std::max(1.0f, style.size);
    const float base_height =
        true_type_font_loaded_ ? font_base_size_ : kGlyphBaseHeight;
    const float scale = size / base_height;
    return (true_type_font_loaded_ ? font_line_height_ : kGlyphBaseHeight) *
        scale;
}

Vec2 OverlayRenderer::ResolveAnchoredTextPosition(
    Vec2 position, const TextMetrics& metrics, UIAnchor anchor) const {
    const Vec2 visual_center =
        (metrics.visible_min + metrics.visible_max) * 0.5f;
    switch (anchor) {
        case UIAnchor::TopCenter:
            position.x -= metrics.layout_size.x * 0.5f;
            position.y -= metrics.visible_min.y;
            break;
        case UIAnchor::TopRight:
            position.x -= metrics.layout_size.x;
            position.y -= metrics.visible_min.y;
            break;
        case UIAnchor::CenterLeft:
            position.y -=
                (metrics.visible_min.y + metrics.visible_max.y) * 0.5f;
            break;
        case UIAnchor::Center:
            position -= visual_center;
            break;
        case UIAnchor::CenterRight:
            position.x -= metrics.layout_size.x;
            position.y -=
                (metrics.visible_min.y + metrics.visible_max.y) * 0.5f;
            break;
        case UIAnchor::BottomLeft:
            position.y -= metrics.visible_max.y;
            break;
        case UIAnchor::BottomCenter:
            position.x -= metrics.layout_size.x * 0.5f;
            position.y -= metrics.visible_max.y;
            break;
        case UIAnchor::BottomRight:
            position.x -= metrics.layout_size.x;
            position.y -= metrics.visible_max.y;
            break;
        case UIAnchor::TopLeft:
        default:
            position.y -= metrics.visible_min.y;
            break;
    }
    return position;
}

Vec2 OverlayRenderer::SnapPixel(Vec2 position) const {
    return Vec2(std::round(position.x), std::round(position.y));
}

UIRect OverlayRenderer::SnapRect(const UIRect& rect) const {
    return {SnapPixel(rect.min), SnapPixel(rect.max)};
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

bool OverlayRenderer::CreateBuiltinTextures(
    const std::vector<std::string>& font_paths) {
    const uint8_t white_pixel[4] = {255, 255, 255, 255};
    white_texture_ = CreateRHITexture(
        device_, 1, 1, RHITextureFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled, white_pixel);

    const bool loaded_true_type = LoadTrueTypeFont(font_paths);
    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter =
        loaded_true_type ? RHISamplerFilter::Linear
                         : RHISamplerFilter::Nearest;
    sampler_desc.mag_filter =
        loaded_true_type ? RHISamplerFilter::Linear
                         : RHISamplerFilter::Nearest;
    sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
    sampler_desc.max_lod = 1.0f;
    overlay_sampler_ = CreateRHISampler(device_, sampler_desc);
    if (!white_texture_ || !overlay_sampler_) {
        return false;
    }

    white_texture_handle_ =
        renderer_->RegisterTexture(
            white_texture_.get(), overlay_sampler_.get());
    if (white_texture_handle_ == INVALID_TEXTURE) {
        return false;
    }

    if (loaded_true_type) {
        ResetDynamicFontAtlas();
        solid_uv_ = Vec2(
            0.5f / static_cast<float>(kDynamicFontAtlasWidth),
            0.5f / static_cast<float>(kDynamicFontAtlasHeight));
        for (uint32_t codepoint = kGlyphFirst;
             codepoint < kGlyphFirst + kGlyphCount; ++codepoint) {
            EnsureGlyph(codepoint);
        }
        if (!UploadFontTextureIfNeeded()) {
            return false;
        }
        return font_texture_handle_ != INVALID_TEXTURE;
    }

    std::vector<uint8_t> atlas(
        kGlyphAtlasWidth * kGlyphAtlasHeight * 4, 0);
    atlas[0] = 255;
    atlas[1] = 255;
    atlas[2] = 255;
    atlas[3] = 255;
    solid_uv_ = Vec2(
        0.5f / static_cast<float>(kGlyphAtlasWidth),
        0.5f / static_cast<float>(kGlyphAtlasHeight));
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
        glyphs_[static_cast<uint32_t>(character)] = {
            .uv_min = Vec2(u0, v0),
            .uv_max = Vec2(u1, v1),
            .size = Vec2(
                static_cast<float>(kGlyphCellWidth),
                static_cast<float>(kGlyphCellHeight)),
            .offset = Vec2(0.0f),
            .advance = character == ' ' ? 4.0f : kGlyphAdvance,
            .visible = character != ' ',
        };
    }

    font_texture_ = CreateRHITexture(
        device_, kGlyphAtlasWidth, kGlyphAtlasHeight,
        RHITextureFormat::R8G8B8A8_UNORM, RHITextureUsage::Sampled,
        atlas.data());

    if (!font_texture_) {
        return false;
    }

    font_texture_handle_ =
        renderer_->RegisterTexture(
            font_texture_.get(), overlay_sampler_.get());
    return font_texture_handle_ != INVALID_TEXTURE;
}

bool OverlayRenderer::LoadTrueTypeFont(
    const std::vector<std::string>& font_paths) {
    const std::filesystem::path font_path = ResolveUIFontPath(font_paths);
    if (font_path.empty()) {
        LOG_WARN(
            "Runtime Overlay UI did not find a CJK-capable UI font; "
            "falling back to ASCII bitmap text");
        return false;
    }

    std::vector<uint8_t> data;
    if (!ReadBinaryFile(font_path, &data)) {
        LOG_WARN(
            "Failed to read Runtime Overlay UI font '{}'; "
            "falling back to ASCII bitmap text",
            font_path.string());
        return false;
    }

    auto* info = new stbtt_fontinfo();
    const int font_offset =
        stbtt_GetFontOffsetForIndex(data.data(), 0);
    if (font_offset < 0 ||
        !stbtt_InitFont(info, data.data(), font_offset)) {
        LOG_WARN(
            "Failed to initialize Runtime Overlay UI font '{}'; "
            "falling back to ASCII bitmap text",
            font_path.string());
        delete info;
        return false;
    }

    int ascent = 0;
    int descent = 0;
    int line_gap = 0;
    stbtt_GetFontVMetrics(info, &ascent, &descent, &line_gap);
    font_data_ = std::move(data);
    font_info_ = info;
    true_type_font_loaded_ = true;
    font_scale_ = stbtt_ScaleForPixelHeight(font_info_, font_base_size_);
    font_ascent_ = static_cast<float>(ascent) * font_scale_;
    font_descent_ = static_cast<float>(descent) * font_scale_;
    font_line_gap_ = static_cast<float>(line_gap) * font_scale_;
    font_line_height_ =
        std::max(1.0f, font_ascent_ - font_descent_ + font_line_gap_);
    LOG_INFO(
        "Runtime Overlay UI font loaded: {}",
        font_path.string());
    return true;
}

void OverlayRenderer::ResetDynamicFontAtlas() {
    glyphs_.clear();
    font_atlas_.assign(
        kDynamicFontAtlasWidth * kDynamicFontAtlasHeight * 4, 0);
    font_atlas_[0] = 255;
    font_atlas_[1] = 255;
    font_atlas_[2] = 255;
    font_atlas_[3] = 255;
    font_atlas_cursor_x_ = 1;
    font_atlas_cursor_y_ = 1;
    font_atlas_row_height_ = 0;
    font_texture_dirty_ = true;
}

bool OverlayRenderer::EnsureGlyph(uint32_t codepoint) const {
    if (glyphs_.find(codepoint) != glyphs_.end()) {
        return true;
    }

    if (!true_type_font_loaded_ || !font_info_) {
        if (codepoint != '?' && glyphs_.find('?') != glyphs_.end()) {
            return true;
        }
        return false;
    }

    uint32_t resolved_codepoint = codepoint;
    if (stbtt_FindGlyphIndex(font_info_, static_cast<int>(codepoint)) == 0 &&
        codepoint != '?') {
        resolved_codepoint = '?';
    }

    if (resolved_codepoint != codepoint) {
        if (!EnsureGlyph(resolved_codepoint)) {
            return false;
        }
        glyphs_[codepoint] = glyphs_.at(resolved_codepoint);
        return true;
    }

    int advance_width = 0;
    int left_side_bearing = 0;
    stbtt_GetCodepointHMetrics(
        font_info_, static_cast<int>(codepoint),
        &advance_width, &left_side_bearing);

    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    stbtt_GetCodepointBitmapBox(
        font_info_, static_cast<int>(codepoint), font_scale_, font_scale_,
        &x0, &y0, &x1, &y1);

    const int glyph_width = std::max(0, x1 - x0);
    const int glyph_height = std::max(0, y1 - y0);
    const float advance =
        std::max(1.0f, static_cast<float>(advance_width) * font_scale_);

    Glyph glyph;
    glyph.size = Vec2(
        static_cast<float>(glyph_width),
        static_cast<float>(glyph_height));
    glyph.offset = Vec2(
        static_cast<float>(x0),
        font_ascent_ + static_cast<float>(y0));
    glyph.advance = advance;
    glyph.visible = glyph_width > 0 && glyph_height > 0;

    if (!glyph.visible) {
        glyphs_[codepoint] = glyph;
        return true;
    }

    constexpr uint32_t kPadding = 1;
    const uint32_t packed_width =
        static_cast<uint32_t>(glyph_width) + kPadding * 2;
    const uint32_t packed_height =
        static_cast<uint32_t>(glyph_height) + kPadding * 2;
    if (packed_width >= kDynamicFontAtlasWidth ||
        packed_height >= kDynamicFontAtlasHeight) {
        LOG_WARN(
            "Runtime Overlay UI glyph U+{:04X} is too large for the atlas",
            codepoint);
        return codepoint == '?' ? false : EnsureGlyph('?');
    }

    if (font_atlas_cursor_x_ + packed_width > kDynamicFontAtlasWidth) {
        font_atlas_cursor_x_ = 1;
        font_atlas_cursor_y_ += font_atlas_row_height_ + kPadding;
        font_atlas_row_height_ = 0;
    }
    if (font_atlas_cursor_y_ + packed_height > kDynamicFontAtlasHeight) {
        LOG_WARN(
            "Runtime Overlay UI font atlas is full; missing glyph U+{:04X}",
            codepoint);
        return codepoint == '?' ? false : EnsureGlyph('?');
    }

    const uint32_t atlas_x = font_atlas_cursor_x_ + kPadding;
    const uint32_t atlas_y = font_atlas_cursor_y_ + kPadding;
    std::vector<uint8_t> glyph_bitmap(
        static_cast<size_t>(glyph_width) *
        static_cast<size_t>(glyph_height));
    stbtt_MakeCodepointBitmap(
        font_info_, glyph_bitmap.data(), glyph_width, glyph_height,
        glyph_width, font_scale_, font_scale_, static_cast<int>(codepoint));

    for (int y = 0; y < glyph_height; ++y) {
        for (int x = 0; x < glyph_width; ++x) {
            const uint8_t alpha =
                glyph_bitmap[static_cast<size_t>(y) *
                             static_cast<size_t>(glyph_width) +
                             static_cast<size_t>(x)];
            const uint32_t pixel_x = atlas_x + static_cast<uint32_t>(x);
            const uint32_t pixel_y = atlas_y + static_cast<uint32_t>(y);
            const size_t offset =
                (static_cast<size_t>(pixel_y) *
                 static_cast<size_t>(kDynamicFontAtlasWidth) +
                 static_cast<size_t>(pixel_x)) *
                4u;
            font_atlas_[offset + 0] = 255;
            font_atlas_[offset + 1] = 255;
            font_atlas_[offset + 2] = 255;
            font_atlas_[offset + 3] = alpha;
        }
    }

    glyph.uv_min = Vec2(
        static_cast<float>(atlas_x) /
            static_cast<float>(kDynamicFontAtlasWidth),
        static_cast<float>(atlas_y) /
            static_cast<float>(kDynamicFontAtlasHeight));
    glyph.uv_max = Vec2(
        static_cast<float>(atlas_x + static_cast<uint32_t>(glyph_width)) /
            static_cast<float>(kDynamicFontAtlasWidth),
        static_cast<float>(atlas_y + static_cast<uint32_t>(glyph_height)) /
            static_cast<float>(kDynamicFontAtlasHeight));
    glyphs_[codepoint] = glyph;

    font_atlas_cursor_x_ += packed_width;
    font_atlas_row_height_ =
        std::max(font_atlas_row_height_, packed_height);
    font_texture_dirty_ = true;
    return true;
}

bool OverlayRenderer::UploadFontTextureIfNeeded() {
    if (!font_texture_dirty_ && font_texture_handle_ != INVALID_TEXTURE) {
        return true;
    }
    if (font_atlas_.empty() || !overlay_sampler_ || !renderer_) {
        return false;
    }

    if (font_texture_handle_ != INVALID_TEXTURE) {
        renderer_->WaitIdle();
        renderer_->DestroyTexture(font_texture_handle_);
        font_texture_handle_ = INVALID_TEXTURE;
        font_texture_.reset();
    }

    font_texture_ = CreateRHITexture(
        device_, kDynamicFontAtlasWidth, kDynamicFontAtlasHeight,
        RHITextureFormat::R8G8B8A8_UNORM, RHITextureUsage::Sampled,
        font_atlas_.data());
    if (!font_texture_) {
        return false;
    }
    font_texture_handle_ =
        renderer_->RegisterTexture(
            font_texture_.get(), overlay_sampler_.get());
    font_texture_dirty_ = false;
    return font_texture_handle_ != INVALID_TEXTURE;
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
    Vec2 resolved_uv_min = uv_min;
    Vec2 resolved_uv_max = uv_max;
    texture = ResolveOverlayTexture(
        texture, &resolved_uv_min, &resolved_uv_max);

    const uint32_t first_vertex =
        static_cast<uint32_t>(vertices_.size());
    const uint32_t first_index =
        static_cast<uint32_t>(indices_.size());
    const Vec4 vertex_color = color.ToVec4();
    vertices_.push_back({
        .position = ToClipPosition(corners[0]),
        .uv = resolved_uv_min,
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[1]),
        .uv = Vec2(resolved_uv_max.x, resolved_uv_min.y),
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[2]),
        .uv = resolved_uv_max,
        .color = vertex_color,
    });
    vertices_.push_back({
        .position = ToClipPosition(corners[3]),
        .uv = Vec2(resolved_uv_min.x, resolved_uv_max.y),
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

void OverlayRenderer::SubmitRetainedDrawList() {
    std::vector<UIRect> clip_stack;
    for (const UiDrawCommand& command : RetainedDrawList().Commands()) {
        if (command.type == UiDrawCommandType::PushClip) {
            UIRect clip = command.rect;
            if (!clip_stack.empty() &&
                !IntersectRect(clip_stack.back(), clip, &clip)) {
                clip = {Vec2(0.0f), Vec2(0.0f)};
            }
            clip_stack.push_back(clip);
            continue;
        }
        if (command.type == UiDrawCommandType::PopClip) {
            if (!clip_stack.empty()) {
                clip_stack.pop_back();
            }
            continue;
        }

        UIRect rect = command.rect;
        if (!clip_stack.empty()) {
            if (command.type == UiDrawCommandType::Line) {
                UIRect bounds{
                    Min(command.rect.min, command.rect.max),
                    Max(command.rect.min, command.rect.max),
                };
                if (!IntersectRect(bounds, clip_stack.back(), nullptr)) {
                    continue;
                }
            } else if (!IntersectRect(command.rect, clip_stack.back(), &rect)) {
                continue;
            }
        }

        switch (command.type) {
            case UiDrawCommandType::Rect:
                if (command.thickness > 0.0f) {
                    RectOutline(
                        rect, command.color, command.thickness,
                        command.radius);
                } else {
                    RectFilled(rect, command.color, command.radius);
                }
                break;
            case UiDrawCommandType::Image: {
                const UIRect uv =
                    AdjustUvForClip(command.rect, rect, command.uv);
                AddQuad(command.texture, SnapRect(rect), uv.min, uv.max,
                        command.color);
                break;
            }
            case UiDrawCommandType::Text:
                Text(
                    ResolveTextPointForRect(rect, command.text_anchor),
                    command.text, command.text_style,
                    command.text_anchor);
                break;
            case UiDrawCommandType::Line:
                Line(
                    command.rect.min, command.rect.max, command.color,
                    std::max(1.0f, command.thickness));
                break;
            case UiDrawCommandType::PushClip:
            case UiDrawCommandType::PopClip:
                break;
        }
    }
}

void OverlayRenderer::AddConvexPolygon(
    TextureHandle texture, std::span<const Vec2> points,
    const UIColor& color) {
    if (color.a <= 0.0f || points.size() < 3) {
        return;
    }
    Vec2 uv_min(0.5f);
    Vec2 uv_max(0.5f);
    texture = ResolveOverlayTexture(texture, &uv_min, &uv_max);

    const uint32_t first_vertex =
        static_cast<uint32_t>(vertices_.size());
    const uint32_t first_index =
        static_cast<uint32_t>(indices_.size());
    const Vec4 vertex_color = color.ToVec4();
    for (const Vec2& point : points) {
        vertices_.push_back({
            .position = ToClipPosition(point),
            .uv = (uv_min + uv_max) * 0.5f,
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

TextureHandle OverlayRenderer::ResolveOverlayTexture(
    TextureHandle texture, Vec2* uv_min, Vec2* uv_max) const {
    if (texture == INVALID_TEXTURE || texture == white_texture_handle_) {
        if (font_texture_handle_ != INVALID_TEXTURE) {
            if (uv_min) *uv_min = solid_uv_;
            if (uv_max) *uv_max = solid_uv_;
            return font_texture_handle_;
        }
        return white_texture_handle_;
    }
    return texture;
}

void OverlayRenderer::AddTextGeometry(
    Vec2 position, std::string_view text,
    const OverlayTextStyle& style, const UIColor& color) {
    const float size = std::max(1.0f, style.size);
    const float base_height =
        true_type_font_loaded_ ? font_base_size_ : kGlyphBaseHeight;
    const float scale = size / base_height;
    const float line_height =
        (true_type_font_loaded_ ? font_line_height_ : kGlyphBaseHeight) *
        scale;
    const Vec2 origin = position;
    Vec2 cursor = origin;

    size_t index = 0;
    while (index < text.size()) {
        const uint32_t codepoint = NextCodepoint(text, &index);
        if (codepoint == '\n') {
            cursor.x = origin.x;
            cursor.y += line_height;
            continue;
        }
        EnsureGlyph(codepoint);
        const Glyph& glyph = GetGlyph(codepoint);
        if (glyph.visible) {
            const Vec2 glyph_min = cursor + glyph.offset * scale;
            const Vec2 glyph_size = glyph.size * scale;
            const UIRect glyph_rect = {glyph_min, glyph_min + glyph_size};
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

const OverlayRenderer::Glyph& OverlayRenderer::GetGlyph(
    uint32_t codepoint) const {
    auto it = glyphs_.find(codepoint);
    if (it != glyphs_.end()) {
        return it->second;
    }
    EnsureGlyph(codepoint);
    it = glyphs_.find(codepoint);
    if (it != glyphs_.end()) {
        return it->second;
    }
    it = glyphs_.find('?');
    if (it != glyphs_.end()) {
        return it->second;
    }
    static const Glyph kMissingGlyph = {
        .size = Vec2(kGlyphCellWidth, kGlyphCellHeight),
        .advance = kGlyphAdvance,
    };
    return kMissingGlyph;
}

}  // namespace leisure
