#include <leisure/editor/asset_preview.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <sstream>
#include <string_view>
#include <utility>

namespace leisure::editor {
namespace {

struct BoundsPreviewVec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct BoundsPreviewVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

bool MatchesKey(const EditorAssetPreviewCacheEntry& entry,
                std::string_view relative_path,
                EditorAssetType type) {
    if (entry.relative_path != relative_path) {
        return false;
    }
    return type == EditorAssetType::Unknown || entry.type == type;
}

std::string_view AssetPathResolutionSourceLabel(
    ResourcePathResolutionSource source) {
    switch (source) {
    case ResourcePathResolutionSource::Empty:
        return "empty";
    case ResourcePathResolutionSource::Absolute:
        return "absolute";
    case ResourcePathResolutionSource::SearchPath:
        return "search path";
    case ResourcePathResolutionSource::WorkingDirectory:
        return "working directory";
    case ResourcePathResolutionSource::MissingSearchPath:
        return "missing under search path";
    case ResourcePathResolutionSource::MissingRelative:
        return "missing relative";
    }
    return "unknown";
}

}  // namespace

EditorAssetPreviewCache::EditorAssetPreviewCache(size_t capacity)
    : capacity_(capacity) {}

const EditorAssetPreviewCacheEntry* EditorAssetPreviewCache::Find(
    const EditorAssetRecord& asset) {
    const EditorAssetPreviewSourceStamp source_stamp =
        MakeAssetPreviewSourceStamp(asset);
    for (auto it = slots_.begin(); it != slots_.end(); ++it) {
        if (!MatchesKey(it->entry, asset.relative_path, asset.type)) {
            continue;
        }
        if (!AssetPreviewSourceStampMatches(
                it->entry.source_stamp, source_stamp)) {
            slots_.erase(it);
            return nullptr;
        }

        it->last_used = next_use_++;
        return &it->entry;
    }
    return nullptr;
}

void EditorAssetPreviewCache::Store(
    const EditorAssetRecord& asset,
    EditorAssetPreviewCacheEntry entry) {
    if (capacity_ == 0) {
        return;
    }

    entry.relative_path = asset.relative_path;
    entry.type = asset.type;
    entry.source_stamp = MakeAssetPreviewSourceStamp(asset);

    for (Slot& slot : slots_) {
        if (!MatchesKey(slot.entry, asset.relative_path, asset.type)) {
            continue;
        }
        slot.entry = std::move(entry);
        slot.last_used = next_use_++;
        return;
    }

    if (slots_.size() >= capacity_) {
        auto oldest = std::min_element(
            slots_.begin(), slots_.end(),
            [](const Slot& lhs, const Slot& rhs) {
                return lhs.last_used < rhs.last_used;
            });
        if (oldest != slots_.end()) {
            slots_.erase(oldest);
        }
    }

    slots_.push_back({std::move(entry), next_use_++});
}

void EditorAssetPreviewCache::Invalidate(
    std::string_view relative_path,
    EditorAssetType type) {
    slots_.erase(
        std::remove_if(
            slots_.begin(), slots_.end(),
            [relative_path, type](const Slot& slot) {
                return MatchesKey(slot.entry, relative_path, type);
            }),
        slots_.end());
}

void EditorAssetPreviewCache::Clear() {
    slots_.clear();
}

size_t EditorAssetPreviewCache::Size() const {
    return slots_.size();
}

size_t EditorAssetPreviewCache::Capacity() const {
    return capacity_;
}

EditorAssetPreviewSourceStamp MakeAssetPreviewSourceStamp(
    const EditorAssetRecord& asset) {
    return {
        asset.size_bytes,
        asset.modified_time_seconds,
        asset.has_modified_time,
    };
}

bool AssetPreviewSourceStampMatches(
    const EditorAssetPreviewSourceStamp& lhs,
    const EditorAssetPreviewSourceStamp& rhs) {
    return lhs.size_bytes == rhs.size_bytes &&
           lhs.modified_time_seconds == rhs.modified_time_seconds &&
           lhs.has_modified_time == rhs.has_modified_time;
}

EditorAssetPreviewSize FitAssetPreviewImage(
    uint32_t source_width,
    uint32_t source_height,
    float available_width,
    float max_height,
    float fallback_size) {
    const float usable_width = std::max(0.0f, available_width);
    const float usable_height = std::max(0.0f, max_height);
    if (usable_width <= 0.0f || usable_height <= 0.0f) {
        return {};
    }

    if (source_width == 0 || source_height == 0) {
        const float size =
            std::min({std::max(1.0f, fallback_size), usable_width,
                      usable_height});
        return {size, size};
    }

    const float aspect =
        static_cast<float>(source_width) / static_cast<float>(source_height);
    float width = std::min(usable_width, usable_height * aspect);
    float height = width / aspect;
    if (height > usable_height) {
        height = usable_height;
        width = height * aspect;
    }
    return {std::max(1.0f, width), std::max(1.0f, height)};
}

bool CanPreviewAssetAsImage(EditorAssetType type) {
    return type == EditorAssetType::Texture ||
           type == EditorAssetType::Environment;
}

std::string BuildAssetPathResolutionDetail(
    const ResourcePathResolution& resolution) {
    std::ostringstream stream;
    stream << "requested '" << resolution.input_path
           << "', resolved '" << resolution.resolved_path
           << "', source "
           << AssetPathResolutionSourceLabel(resolution.source)
           << ", exists " << (resolution.exists ? "yes" : "no")
           << ", inside search path "
           << (resolution.inside_search_path ? "yes" : "no");
    if (!resolution.matched_search_path.empty()) {
        stream << ", matched search path '"
               << resolution.matched_search_path << "'";
    }
    if (resolution.input_absolute) {
        stream << ", absolute reference yes";
    }
    if (resolution.escaped_search_path) {
        stream << ", escaped search path yes";
    }
    return stream.str();
}

std::string ShaderPropertyTypeName(ShaderPropertyType type) {
    switch (type) {
    case ShaderPropertyType::Float:
        return "Float";
    case ShaderPropertyType::Int:
        return "Int";
    case ShaderPropertyType::Vector2:
        return "Vector2";
    case ShaderPropertyType::Vector3:
        return "Vector3";
    case ShaderPropertyType::Vector4:
        return "Vector4";
    case ShaderPropertyType::Matrix4:
        return "Matrix4";
    case ShaderPropertyType::Unknown:
        break;
    }
    return "Unknown";
}

std::string ShaderTextureDimensionName(ShaderTextureDimension dimension) {
    switch (dimension) {
    case ShaderTextureDimension::Texture2D:
        return "Texture2D";
    case ShaderTextureDimension::TextureCube:
        return "TextureCube";
    case ShaderTextureDimension::Unknown:
        break;
    }
    return "Unknown";
}

std::string ShaderDescriptorTypeName(RHIDescriptorType type) {
    switch (type) {
    case RHIDescriptorType::CombinedImageSampler:
        return "CombinedImageSampler";
    case RHIDescriptorType::UniformBuffer:
        return "UniformBuffer";
    case RHIDescriptorType::StorageBuffer:
        return "StorageBuffer";
    }
    return "Unknown";
}

EditorShaderLayoutPreview BuildShaderLayoutPreview(
    const ShaderLayout& layout) {
    EditorShaderLayoutPreview preview;
    preview.properties.reserve(layout.push_constant_properties.size());
    for (const ShaderProperty& property :
         layout.push_constant_properties) {
        preview.properties.push_back({
            property.name,
            ShaderPropertyTypeName(property.type),
            property.offset,
            property.size,
        });
    }

    preview.textures.reserve(layout.texture_bindings.size());
    for (const ShaderTextureBinding& texture : layout.texture_bindings) {
        preview.textures.push_back({
            texture.name,
            texture.set,
            texture.binding,
        });
    }

    preview.descriptors.reserve(layout.descriptor_bindings.size());
    for (const ShaderDescriptorBinding& descriptor :
         layout.descriptor_bindings) {
        preview.descriptors.push_back({
            descriptor.name,
            ShaderDescriptorTypeName(descriptor.descriptor_type),
            ShaderTextureDimensionName(descriptor.texture_dimension),
            descriptor.set,
            descriptor.binding,
            descriptor.descriptor_count,
        });
    }
    return preview;
}

EditorAssetBoundsPreview ProjectAssetBoundsPreview(
    float min_x,
    float min_y,
    float min_z,
    float max_x,
    float max_y,
    float max_z,
    float width,
    float height,
    float padding) {
    EditorAssetBoundsPreview preview;
    if (width <= 0.0f || height <= 0.0f ||
        !std::isfinite(width) || !std::isfinite(height)) {
        return preview;
    }

    const float clamped_padding =
        std::clamp(padding, 0.0f, std::min(width, height) * 0.45f);
    const float usable_width = width - clamped_padding * 2.0f;
    const float usable_height = height - clamped_padding * 2.0f;
    if (usable_width <= 0.0f || usable_height <= 0.0f) {
        return preview;
    }

    const BoundsPreviewVec3 min_corner{
        std::min(min_x, max_x),
        std::min(min_y, max_y),
        std::min(min_z, max_z),
    };
    const BoundsPreviewVec3 max_corner{
        std::max(min_x, max_x),
        std::max(min_y, max_y),
        std::max(min_z, max_z),
    };
    const BoundsPreviewVec3 center{
        (min_corner.x + max_corner.x) * 0.5f,
        (min_corner.y + max_corner.y) * 0.5f,
        (min_corner.z + max_corner.z) * 0.5f,
    };
    const BoundsPreviewVec3 extent{
        max_corner.x - min_corner.x,
        max_corner.y - min_corner.y,
        max_corner.z - min_corner.z,
    };
    float max_extent =
        std::max({std::abs(extent.x), std::abs(extent.y),
                  std::abs(extent.z), 1.0e-4f});

    const std::array<BoundsPreviewVec3, 8> corners = {{
        {min_corner.x, min_corner.y, min_corner.z},
        {max_corner.x, min_corner.y, min_corner.z},
        {max_corner.x, max_corner.y, min_corner.z},
        {min_corner.x, max_corner.y, min_corner.z},
        {min_corner.x, min_corner.y, max_corner.z},
        {max_corner.x, min_corner.y, max_corner.z},
        {max_corner.x, max_corner.y, max_corner.z},
        {min_corner.x, max_corner.y, max_corner.z},
    }};

    std::array<BoundsPreviewVec2, 8> projected = {};
    BoundsPreviewVec2 projected_min{
        std::numeric_limits<float>::max(),
        std::numeric_limits<float>::max(),
    };
    BoundsPreviewVec2 projected_max{
        std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest(),
    };
    for (size_t index = 0; index < corners.size(); ++index) {
        const BoundsPreviewVec3 normalized{
            (corners[index].x - center.x) / max_extent,
            (corners[index].y - center.y) / max_extent,
            (corners[index].z - center.z) / max_extent,
        };
        projected[index] = {
            normalized.x * 0.9f + normalized.z * 0.45f,
            -normalized.y * 0.9f + normalized.z * 0.32f,
        };
        projected_min.x = std::min(projected_min.x, projected[index].x);
        projected_min.y = std::min(projected_min.y, projected[index].y);
        projected_max.x = std::max(projected_max.x, projected[index].x);
        projected_max.y = std::max(projected_max.y, projected[index].y);
    }

    BoundsPreviewVec2 projected_size{
        projected_max.x - projected_min.x,
        projected_max.y - projected_min.y,
    };
    projected_size.x = std::max(projected_size.x, 1.0e-4f);
    projected_size.y = std::max(projected_size.y, 1.0e-4f);
    const float scale = std::min(
        usable_width / projected_size.x,
        usable_height / projected_size.y);
    const BoundsPreviewVec2 projected_center{
        (projected_min.x + projected_max.x) * 0.5f,
        (projected_min.y + projected_max.y) * 0.5f,
    };
    const BoundsPreviewVec2 canvas_center{width * 0.5f, height * 0.5f};

    for (size_t index = 0; index < projected.size(); ++index) {
        preview.corners[index] = {
            canvas_center.x +
                (projected[index].x - projected_center.x) * scale,
            canvas_center.y +
                (projected[index].y - projected_center.y) * scale,
        };
    }
    preview.valid = true;
    return preview;
}

}  // namespace leisure::editor
