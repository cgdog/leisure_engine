#pragma once

#include <array>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

#include <leisure/core/resource_path_resolver.h>
#include <leisure/editor/asset_database.h>
#include <leisure/math/math.h>
#include <leisure/render/handles.h>
#include <leisure/render/shader.h>

namespace leisure::editor {

struct EditorAssetPreviewSize {
    float width = 0.0f;
    float height = 0.0f;
};

struct EditorAssetBoundsPreviewPoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct EditorAssetBoundsPreview {
    std::array<EditorAssetBoundsPreviewPoint, 8> corners = {};
    bool valid = false;
};

struct EditorAssetPreviewSourceStamp {
    uintmax_t size_bytes = 0;
    int64_t modified_time_seconds = 0;
    bool has_modified_time = false;
};

struct EditorShaderPropertyPreview {
    std::string name;
    std::string type;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct EditorShaderTexturePreview {
    std::string name;
    uint32_t set = 0;
    uint32_t binding = 0;
};

struct EditorShaderDescriptorPreview {
    std::string name;
    std::string type;
    std::string texture_dimension;
    uint32_t set = 0;
    uint32_t binding = 0;
    uint32_t descriptor_count = 1;
};

struct EditorShaderLayoutPreview {
    std::vector<EditorShaderPropertyPreview> properties;
    std::vector<EditorShaderTexturePreview> textures;
    std::vector<EditorShaderDescriptorPreview> descriptors;
};

struct EditorAssetPreviewCacheEntry {
    std::string relative_path;
    EditorAssetType type = EditorAssetType::Unknown;
    EditorAssetPreviewSourceStamp source_stamp;
    bool success = false;
    std::string status;

    TextureHandle texture = INVALID_TEXTURE;
    uint32_t width = 0;
    uint32_t height = 0;

    uint32_t mesh_count = 0;
    uint32_t mesh_instance_count = 0;
    uint32_t material_count = 0;
    uint32_t texture_count = 0;
    uint32_t node_count = 0;
    uint32_t animation_count = 0;
    bool has_bounds = false;
    Vec3 bounds_min = Vec3(0.0f);
    Vec3 bounds_max = Vec3(0.0f);

    std::string material_name;
    Vec4 material_base_color = Vec4(1.0f);
    float material_roughness = 0.6f;
    float material_metallic = 0.0f;
    std::string material_albedo_texture_path;

    std::string scene_name;
    std::string scene_active_camera_id;
    std::string scene_environment_path;
    uint32_t scene_entity_count = 0;
    uint32_t scene_visible_entity_count = 0;
    uint32_t scene_mesh_count = 0;
    uint32_t scene_camera_count = 0;
    uint32_t scene_light_count = 0;
    uint32_t scene_physics_body_count = 0;
    bool scene_environment_enabled = false;
    bool scene_used_backup = false;

    std::string shader_entry_point;
    std::string shader_stage;
    uint32_t shader_push_constant_size = 0;
    uint32_t shader_property_count = 0;
    uint32_t shader_texture_count = 0;
    uint32_t shader_descriptor_count = 0;
    std::vector<EditorShaderPropertyPreview> shader_properties;
    std::vector<EditorShaderTexturePreview> shader_textures;
    std::vector<EditorShaderDescriptorPreview> shader_descriptors;
};

class EditorAssetPreviewCache {
public:
    explicit EditorAssetPreviewCache(size_t capacity = 64);

    const EditorAssetPreviewCacheEntry* Find(const EditorAssetRecord& asset);
    void Store(const EditorAssetRecord& asset,
               EditorAssetPreviewCacheEntry entry);
    void Invalidate(std::string_view relative_path,
                    EditorAssetType type = EditorAssetType::Unknown);
    void Clear();

    size_t Size() const;
    size_t Capacity() const;

private:
    struct Slot {
        EditorAssetPreviewCacheEntry entry;
        uint64_t last_used = 0;
    };

    size_t capacity_ = 0;
    uint64_t next_use_ = 1;
    std::vector<Slot> slots_;
};

EditorAssetPreviewSourceStamp MakeAssetPreviewSourceStamp(
    const EditorAssetRecord& asset);

bool AssetPreviewSourceStampMatches(
    const EditorAssetPreviewSourceStamp& lhs,
    const EditorAssetPreviewSourceStamp& rhs);

EditorAssetPreviewSize FitAssetPreviewImage(
    uint32_t source_width,
    uint32_t source_height,
    float available_width,
    float max_height,
    float fallback_size = 96.0f);

bool CanPreviewAssetAsImage(EditorAssetType type);

std::string BuildAssetPathResolutionDetail(
    const ResourcePathResolution& resolution);

std::string ShaderPropertyTypeName(ShaderPropertyType type);

std::string ShaderTextureDimensionName(ShaderTextureDimension dimension);

std::string ShaderDescriptorTypeName(RHIDescriptorType type);

EditorShaderLayoutPreview BuildShaderLayoutPreview(
    const ShaderLayout& layout);

EditorAssetBoundsPreview ProjectAssetBoundsPreview(
    float min_x,
    float min_y,
    float min_z,
    float max_x,
    float max_y,
    float max_z,
    float width,
    float height,
    float padding = 12.0f);

}  // namespace leisure::editor
