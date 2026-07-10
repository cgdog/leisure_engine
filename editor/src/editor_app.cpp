#include <leisure/editor/editor_app.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <leisure/core/logger.h>
#include <leisure/core/performance_stats.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/resource_manager.h>
#include <leisure/editor/asset_diagnostics.h>
#include <leisure/editor/asset_preview.h>
#include <leisure/editor/asset_reference.h>
#include <leisure/editor/editor_bounds.h>
#include <leisure/editor/editor_gizmo.h>
#include <leisure/editor/editor_runtime_inspection.h>
#include <leisure/editor/editor_material_asset.h>
#include <leisure/editor/editor_status.h>
#include <leisure/editor/editor_transform.h>
#include <leisure/editor/editor_viewport_drop.h>
#include <leisure/input/input_device.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/render/render_graph.h>
#include <leisure/render/render_texture.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

namespace leisure::editor {
namespace {

constexpr std::string_view kEditorAssetPayloadType = "LE_EDITOR_ASSET";
constexpr std::string_view kEditorEntityPayloadType = "LE_EDITOR_ENTITY";
constexpr std::array<std::string_view, 5> kLightTypeLabels = {
    "Ambient",
    "Directional",
    "Point",
    "Spot",
    "Area",
};
constexpr std::array<std::string_view, 2> kCameraProjectionLabels = {
    "Perspective",
    "Orthographic",
};
constexpr std::array<EditorAssetType, 8> kAssetTypeFilters = {
    EditorAssetType::Unknown,
    EditorAssetType::Scene,
    EditorAssetType::GLTF,
    EditorAssetType::Texture,
    EditorAssetType::Environment,
    EditorAssetType::Material,
    EditorAssetType::Shader,
    EditorAssetType::ShaderSource,
};
constexpr std::array<std::string_view, 3> kPhysicsMotionLabels = {
    "Static",
    "Kinematic",
    "Dynamic",
};
constexpr std::array<std::string_view, 5> kPhysicsShapeLabels = {
    "Box",
    "Sphere",
    "Capsule",
    "Cylinder",
    "Cone",
};
constexpr std::array<EditorAssetUsageFilter, 4> kAssetUsageFilters = {
    EditorAssetUsageFilter::All,
    EditorAssetUsageFilter::Used,
    EditorAssetUsageFilter::Unused,
    EditorAssetUsageFilter::Issues,
};
constexpr std::array<EditorAssetSortMode, 4> kAssetSortModes = {
    EditorAssetSortMode::TypeThenPath,
    EditorAssetSortMode::Path,
    EditorAssetSortMode::ModifiedNewest,
    EditorAssetSortMode::SizeLargest,
};
constexpr std::array<EditorAssetReferenceFilter, 6> kAssetReferenceFilters = {
    EditorAssetReferenceFilter::All,
    EditorAssetReferenceFilter::Issues,
    EditorAssetReferenceFilter::Missing,
    EditorAssetReferenceFilter::OutsideAssetRoot,
    EditorAssetReferenceFilter::NotIndexed,
    EditorAssetReferenceFilter::TypeMismatch,
};
constexpr std::array<std::array<size_t, 2>, 12> kAssetPreviewBoundsEdges = {{
    {0, 1},
    {1, 2},
    {2, 3},
    {3, 0},
    {4, 5},
    {5, 6},
    {6, 7},
    {7, 4},
    {0, 4},
    {1, 5},
    {2, 6},
    {3, 7},
}};
constexpr float kAssetBrowserAssetListHeight = 118.0f;
constexpr float kAssetBrowserReferenceListHeight = 120.0f;
constexpr const char* kEditorNoteMetadataKey = "editor.note";

const char* EnabledLabel(bool enabled) {
    return enabled ? "enabled" : "disabled";
}

const char* TextureColorSpaceLabel(bool srgb) {
    return srgb ? "sRGB" : "linear";
}

std::filesystem::path NormalizeUserPath(std::string_view value) {
    if (value.empty()) {
        return {};
    }
    std::filesystem::path path{std::string(value)};
    if (path.is_relative()) {
        path = std::filesystem::current_path() / path;
    }

    std::error_code error;
    std::filesystem::path canonical =
        std::filesystem::weakly_canonical(path, error);
    if (!error) {
        return canonical;
    }
    return path.lexically_normal();
}

std::string PathInputString(const std::filesystem::path& path) {
    return path.lexically_normal().string();
}

std::string NormalizeAssetReferenceString(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    constexpr std::string_view game_prefix = "game://";
    if (path.starts_with(game_prefix)) {
        path.remove_prefix(game_prefix.size());
    }
    return std::filesystem::path(path)
        .lexically_normal()
        .generic_string();
}

std::string GameResourceIdentifier(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    if (path.find("://") != std::string_view::npos) {
        return std::string(path);
    }
    return "game://" + NormalizeAssetReferenceString(path);
}

std::string ProjectNameForRoot(const std::filesystem::path& root) {
    const std::string name = root.filename().string();
    return name.empty() ? "Untitled" : name;
}

std::string DirectoryBaseName(std::string_view directory) {
    if (directory.empty()) {
        return {};
    }
    const std::filesystem::path path{std::string(directory)};
    return path.filename().string();
}

std::string_view AssetTypeFilterLabel(EditorAssetType type) {
    switch (type) {
        case EditorAssetType::Unknown:
            return "All Types";
        case EditorAssetType::Scene:
            return "Scene";
        case EditorAssetType::GLTF:
            return "glTF";
        case EditorAssetType::Texture:
            return "Texture";
        case EditorAssetType::Environment:
            return "Environment";
        case EditorAssetType::Material:
            return "Material";
        case EditorAssetType::Shader:
            return "Shader";
        case EditorAssetType::ShaderSource:
            return "Shader Source";
    }
    return "All Types";
}

std::string_view ShaderStageName(RHIShaderStage stage) {
    switch (stage) {
        case RHIShaderStage::Vertex:
            return "Vertex";
        case RHIShaderStage::Fragment:
            return "Fragment";
        case RHIShaderStage::Compute:
            return "Compute";
    }
    return "Unknown";
}

std::string_view ShaderReloadStateName(ShaderReloadState state) {
    switch (state) {
        case ShaderReloadState::Idle:
            return "Idle";
        case ShaderReloadState::Pending:
            return "Pending";
        case ShaderReloadState::Reloaded:
            return "Reloaded";
        case ShaderReloadState::Failed:
            return "Failed";
    }
    return "Unknown";
}

std::string_view ShaderPassTypeName(ShaderPassType type) {
    switch (type) {
        case ShaderPassType::Forward:
            return "Forward";
        case ShaderPassType::ShadowCaster:
            return "ShadowCaster";
        case ShaderPassType::DepthOnly:
            return "DepthOnly";
        case ShaderPassType::GBuffer:
            return "GBuffer";
        case ShaderPassType::Overlay:
            return "Overlay";
        case ShaderPassType::Custom:
            return "Custom";
    }
    return "Unknown";
}

template <typename PreviewState>
void FillShaderPreviewFields(PreviewState* preview,
                             const ShaderLayout& layout,
                             RHIShaderStage stage,
                             std::string_view entry_point) {
    if (!preview) {
        return;
    }
    preview->shader_entry_point = std::string(entry_point);
    preview->shader_stage = std::string(ShaderStageName(stage));
    preview->shader_push_constant_size = layout.push_constant_size;
    preview->shader_property_count =
        static_cast<uint32_t>(layout.push_constant_properties.size());
    preview->shader_texture_count =
        static_cast<uint32_t>(layout.texture_bindings.size());
    preview->shader_descriptor_count =
        static_cast<uint32_t>(layout.descriptor_bindings.size());
    const EditorShaderLayoutPreview layout_preview =
        BuildShaderLayoutPreview(layout);
    preview->shader_properties = layout_preview.properties;
    preview->shader_textures = layout_preview.textures;
    preview->shader_descriptors = layout_preview.descriptors;
}

std::string BuildShaderLayoutSummary(const EditorAssetPreviewCacheEntry& preview) {
    std::ostringstream detail;
    detail << preview.shader_stage << " entry '" << preview.shader_entry_point
           << "', push constants " << preview.shader_push_constant_size
           << " bytes, " << preview.shader_property_count
           << " properties, " << preview.shader_texture_count
           << " textures, " << preview.shader_descriptor_count
           << " descriptors";
    if (!preview.shader_properties.empty()) {
        detail << "; properties ";
        const size_t max_count =
            std::min<size_t>(preview.shader_properties.size(), 4);
        for (size_t index = 0; index < max_count; ++index) {
            if (index > 0) {
                detail << ", ";
            }
            const EditorShaderPropertyPreview& property =
                preview.shader_properties[index];
            detail << property.name << "(" << property.type << ")";
        }
        if (preview.shader_properties.size() > max_count) {
            detail << ", ...";
        }
    }
    if (!preview.shader_textures.empty()) {
        detail << "; textures ";
        const size_t max_count =
            std::min<size_t>(preview.shader_textures.size(), 4);
        for (size_t index = 0; index < max_count; ++index) {
            if (index > 0) {
                detail << ", ";
            }
            detail << preview.shader_textures[index].name;
        }
        if (preview.shader_textures.size() > max_count) {
            detail << ", ...";
        }
    }
    return detail.str();
}

std::string_view DirtyMaterialProjectActionText(ProjectAction action) {
    switch (action) {
    case ProjectAction::NewScene:
        return "creating a new scene";
    case ProjectAction::LoadScene:
        return "loading a scene";
    case ProjectAction::NewProject:
        return "creating a new project";
    case ProjectAction::OpenProject:
        return "opening a project";
    case ProjectAction::Exit:
        return "closing the editor";
    case ProjectAction::None:
        break;
    }
    return "project or scene actions";
}

bool RegularFileExists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::string FormatAssetSize(uintmax_t bytes) {
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * 1024.0;
    std::ostringstream stream;
    if (bytes >= static_cast<uintmax_t>(kMiB)) {
        stream << std::fixed << std::setprecision(2)
               << static_cast<double>(bytes) / kMiB << " MiB";
    } else if (bytes >= static_cast<uintmax_t>(kKiB)) {
        stream << std::fixed << std::setprecision(1)
               << static_cast<double>(bytes) / kKiB << " KiB";
    } else {
        stream << bytes << " B";
    }
    return stream.str();
}

std::string FormatAssetModifiedTime(const EditorAssetRecord& asset) {
    if (!asset.has_modified_time) {
        return "unknown";
    }
    const std::time_t modified_time =
        static_cast<std::time_t>(asset.modified_time_seconds);
    std::tm local_time{};
#if defined(_WIN32)
    if (localtime_s(&local_time, &modified_time) != 0) {
        return std::to_string(asset.modified_time_seconds) + " unix seconds";
    }
#else
    if (::localtime_r(&modified_time, &local_time) == nullptr) {
        return std::to_string(asset.modified_time_seconds) + " unix seconds";
    }
#endif
    std::ostringstream stream;
    stream << std::put_time(&local_time, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

std::string FormatReloadEventTime(
    std::chrono::system_clock::time_point time) {
    if (time.time_since_epoch().count() == 0) {
        return "never";
    }
    const std::time_t value = std::chrono::system_clock::to_time_t(time);
    std::tm local_time{};
#if defined(_WIN32)
    if (localtime_s(&local_time, &value) != 0) {
        return "unavailable";
    }
#else
    if (::localtime_r(&value, &local_time) == nullptr) {
        return "unavailable";
    }
#endif
    std::ostringstream stream;
    stream << std::put_time(&local_time, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

bool HasNonWhitespace(std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](char value) {
        return value != ' ' && value != '\t' && value != '\n' &&
               value != '\r';
    });
}

std::string EditorMetadataMergeKey(const EditorEntityId& id,
                                   std::string_view key) {
    return "entity:" + id + ":metadata:" + std::string(key);
}

std::string AssetFileStatus(const EditorAssetRecord& asset) {
    std::error_code error;
    if (!std::filesystem::exists(asset.absolute_path, error)) {
        return "missing";
    }
    if (error) {
        return "error: " + error.message();
    }
    if (!std::filesystem::is_regular_file(asset.absolute_path, error)) {
        return error ? "error: " + error.message() : "not a regular file";
    }
    return "available";
}

std::string AssetReferenceStatus(const EditorAssetReference& reference) {
    return std::string(AssetReferenceStatusLabel(reference.status));
}

std::string AssetReferenceCatalogStatus(
    const EditorAssetReference& reference) {
    return std::string(
        AssetReferenceCatalogStatusLabel(reference.catalog_status));
}

std::string GizmoAxisLabel(EditorGizmoAxis axis) {
    switch (axis) {
    case EditorGizmoAxis::X:
        return "X";
    case EditorGizmoAxis::Y:
        return "Y";
    case EditorGizmoAxis::Z:
        return "Z";
    case EditorGizmoAxis::None:
    default:
        return "none";
    }
}

Vec4 GizmoAxisColor(EditorGizmoAxis axis) {
    switch (axis) {
    case EditorGizmoAxis::X:
        return Vec4(0.95f, 0.18f, 0.16f, 1.0f);
    case EditorGizmoAxis::Y:
        return Vec4(0.22f, 0.78f, 0.32f, 1.0f);
    case EditorGizmoAxis::Z:
        return Vec4(0.24f, 0.45f, 1.0f, 1.0f);
    case EditorGizmoAxis::None:
    default:
        return Vec4(0.85f, 0.85f, 0.85f, 1.0f);
    }
}

Vec4 LightOverlayColor(EditorLightType type, float alpha = 0.8f) {
    switch (type) {
    case EditorLightType::Ambient:
        return Vec4(0.62f, 0.78f, 1.0f, alpha);
    case EditorLightType::Directional:
        return Vec4(1.0f, 0.9f, 0.48f, alpha);
    case EditorLightType::Point:
        return Vec4(1.0f, 0.64f, 0.34f, alpha);
    case EditorLightType::Spot:
        return Vec4(1.0f, 0.78f, 0.42f, alpha);
    case EditorLightType::Area:
        return Vec4(0.62f, 0.86f, 1.0f, alpha);
    }
    return Vec4(0.9f, 0.9f, 0.9f, alpha);
}

bool IsDirectChildDirectory(std::string_view directory,
                            std::string_view parent) {
    if (directory.empty()) {
        return false;
    }
    if (parent.empty()) {
        return directory.find('/') == std::string_view::npos;
    }
    if (directory.size() <= parent.size() ||
        directory.substr(0, parent.size()) != parent ||
        directory[parent.size()] != '/') {
        return false;
    }
    const std::string_view remainder =
        directory.substr(parent.size() + 1);
    return !remainder.empty() &&
        remainder.find('/') == std::string_view::npos;
}

int LightTypeToIndex(EditorLightType type) {
    switch (type) {
    case EditorLightType::Ambient:
        return 0;
    case EditorLightType::Directional:
        return 1;
    case EditorLightType::Point:
        return 2;
    case EditorLightType::Spot:
        return 3;
    case EditorLightType::Area:
        return 4;
    }
    return 1;
}

EditorLightType LightTypeFromIndex(int index) {
    switch (index) {
    case 0:
        return EditorLightType::Ambient;
    case 2:
        return EditorLightType::Point;
    case 3:
        return EditorLightType::Spot;
    case 4:
        return EditorLightType::Area;
    case 1:
    default:
        return EditorLightType::Directional;
    }
}

int CameraProjectionToIndex(EditorCameraProjection projection) {
    switch (projection) {
    case EditorCameraProjection::Perspective:
        return 0;
    case EditorCameraProjection::Orthographic:
        return 1;
    }
    return 0;
}

EditorCameraProjection CameraProjectionFromIndex(int index) {
    switch (index) {
    case 1:
        return EditorCameraProjection::Orthographic;
    case 0:
    default:
        return EditorCameraProjection::Perspective;
    }
}

std::string_view RuntimeCameraProjectionLabel(
    EditorRuntimeCameraProjection projection) {
    switch (projection) {
    case EditorRuntimeCameraProjection::Perspective:
        return "Perspective";
    case EditorRuntimeCameraProjection::Orthographic:
        return "Orthographic";
    }
    return "Perspective";
}

std::string_view RuntimeLightTypeLabel(EditorRuntimeLightType type) {
    switch (type) {
    case EditorRuntimeLightType::Ambient:
        return "Ambient";
    case EditorRuntimeLightType::Directional:
        return "Directional";
    case EditorRuntimeLightType::Point:
        return "Point";
    case EditorRuntimeLightType::Spot:
        return "Spot";
    case EditorRuntimeLightType::Area:
        return "Area";
    case EditorRuntimeLightType::None:
        return "None";
    }
    return "None";
}

bool LightUsesDirection(EditorLightType type) {
    return type == EditorLightType::Directional ||
        type == EditorLightType::Spot ||
        type == EditorLightType::Area;
}

bool LightUsesPosition(EditorLightType type) {
    return EditorLightUsesPosition(type);
}

bool LightUsesRange(EditorLightType type) {
    return type == EditorLightType::Point ||
        type == EditorLightType::Spot ||
        type == EditorLightType::Area;
}

Vec3 NormalizeOrDefault(const Vec3& value, const Vec3& fallback) {
    if (Length(value) > 0.0001f) {
        return Normalize(value);
    }
    return Normalize(fallback);
}

EditorLightComponentData MakeDefaultLight(EditorLightType type) {
    EditorLightComponentData light;
    light.type = type;
    light.color = Vec3(1.0f);

    switch (type) {
    case EditorLightType::Ambient:
        light.intensity = 0.2f;
        break;
    case EditorLightType::Directional:
        light.color = Vec3(1.0f, 0.96f, 0.9f);
        light.intensity = 1.2f;
        light.direction =
            Normalize(Vec3(-0.4f, -1.0f, -0.5f));
        break;
    case EditorLightType::Point:
        light.color = Vec3(1.0f, 0.86f, 0.68f);
        light.intensity = 4.0f;
        light.position = Vec3(0.0f, 2.0f, 0.0f);
        light.range = 8.0f;
        break;
    case EditorLightType::Spot:
        light.color = Vec3(1.0f, 0.92f, 0.78f);
        light.intensity = 6.0f;
        light.position = Vec3(0.0f, 3.0f, 2.0f);
        light.direction =
            Normalize(Vec3(0.0f, -1.0f, -0.35f));
        light.range = 12.0f;
        break;
    case EditorLightType::Area:
        light.color = Vec3(0.85f, 0.92f, 1.0f);
        light.intensity = 3.0f;
        light.position = Vec3(0.0f, 3.0f, 0.0f);
        light.direction = Vec3(0.0f, -1.0f, 0.0f);
        light.range = 10.0f;
        break;
    }

    return light;
}

int PhysicsMotionToIndex(PhysicsMotionType type) {
    switch (type) {
    case PhysicsMotionType::Static:
        return 0;
    case PhysicsMotionType::Kinematic:
        return 1;
    case PhysicsMotionType::Dynamic:
        return 2;
    }
    return 0;
}

PhysicsMotionType PhysicsMotionFromIndex(int index) {
    switch (index) {
    case 1:
        return PhysicsMotionType::Kinematic;
    case 2:
        return PhysicsMotionType::Dynamic;
    case 0:
    default:
        return PhysicsMotionType::Static;
    }
}

int PhysicsShapeToIndex(PhysicsShapeType type) {
    switch (type) {
    case PhysicsShapeType::Box:
        return 0;
    case PhysicsShapeType::Sphere:
        return 1;
    case PhysicsShapeType::Capsule:
        return 2;
    case PhysicsShapeType::Cylinder:
        return 3;
    case PhysicsShapeType::Cone:
        return 4;
    }
    return 0;
}

PhysicsShapeType PhysicsShapeFromIndex(int index) {
    switch (index) {
    case 1:
        return PhysicsShapeType::Sphere;
    case 2:
        return PhysicsShapeType::Capsule;
    case 3:
        return PhysicsShapeType::Cylinder;
    case 4:
        return PhysicsShapeType::Cone;
    case 0:
    default:
        return PhysicsShapeType::Box;
    }
}

Vec3 PositiveScale(const Vec3& scale) {
    return Max(Vec3(std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)),
               Vec3(0.001f));
}

float MaxComponent(const Vec3& value) {
    return std::max({value.x, value.y, value.z});
}

EditorPhysicsBodyComponentData MakeDefaultPhysicsBody(
    const EditorEntity& entity) {
    EditorPhysicsBodyComponentData body;
    const Vec3 size = PositiveScale(entity.transform.scale);
    body.half_extents = size * 0.5f;
    body.radius = std::max(0.001f, MaxComponent(size) * 0.5f);
    body.half_height = std::max(0.001f, size.y * 0.5f);

    if (entity.has_mesh) {
        if (entity.mesh.name == "sphere" ||
            entity.mesh.name == "icosphere") {
            body.shape_type = PhysicsShapeType::Sphere;
            body.radius =
                std::max(0.001f, MaxComponent(size) * 0.5f);
        } else if (entity.mesh.name == "capsule") {
            body.shape_type = PhysicsShapeType::Capsule;
            body.radius =
                std::max(0.001f, std::max(size.x, size.z) * 0.5f);
        } else if (entity.mesh.name == "cylinder") {
            body.shape_type = PhysicsShapeType::Cylinder;
            body.radius =
                std::max(0.001f, std::max(size.x, size.z) * 0.5f);
        } else if (entity.mesh.name == "cone") {
            body.shape_type = PhysicsShapeType::Cone;
            body.radius =
                std::max(0.001f, std::max(size.x, size.z) * 0.5f);
        }
    }
    return body;
}

}  // namespace

int EditorApp::Run(int argc, char** argv) {
    SetLogLevel(LogLevel::Debug);
    if (!Initialize(argc, argv)) {
        return 1;
    }

    engine_.Run();
    CleanupViewportRenderTargets();
    return 0;
}

bool EditorApp::Initialize(int argc, char** argv) {
    (void)argc;
    (void)argv;
    std::string runtime_path_error;
    const auto runtime_paths = RuntimePaths::Discover(
        "Leisure Editor", RuntimePathOverrides{}, &runtime_path_error);
    if (!runtime_paths) {
        LOG_ERROR("Failed to discover editor runtime paths: {}",
                  runtime_path_error);
        return false;
    }
    project_root_ = runtime_paths->RuntimeRoot();
    asset_root_ = runtime_paths->GameResourceRoot();
    user_data_root_ = runtime_paths->UserDataRoot();
    current_scene_path_ = project_root_ / "editor_scene.lescene";
    project_ = EditorProject::CreateDefault(project_root_);
    project_.asset_root =
        MakeProjectRelativePath(project_root_, asset_root_);
    project_name_ = project_.name;
    UpdateProjectInputs();
    LoadEditorSettings();

    EngineConfig config;
    config.application_name = "Leisure Editor";
    config.window_title = "Leisure Editor";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;
    config.enable_physics = true;
    config.enable_shader_hot_reload = true;

    if (!engine_.Initialize(config)) {
        LOG_ERROR("Failed to initialize Leisure Editor");
        return false;
    }

    if (!CreateDefaultScene()) {
        return false;
    }
    RefreshAssets();

    engine_.SetToolUICallback(
        [this](ToolUI& ui) {
            DrawToolUI(ui);
        });
    engine_.SetRenderGraphCallback(
        [this](RenderGraph& graph, const RenderFrameData& frame_data) {
            AddViewportRenderGraphPass(graph, frame_data);
        });
    engine_.SetUpdateCallback(
        [this](float delta_time) {
            HandleEditorCameraInput(delta_time);
        });
    engine_.SetCloseRequestCallback(
        [this]() {
            const EditorCloseAction close_action = DecideEditorCloseAction(
                play_session_.IsInPlayMode(),
                project_action_guard_.HasPendingAction(),
                HasDirtyMaterialAssetPreview(),
                document_.IsDirty());
            switch (close_action) {
            case EditorCloseAction::StopPlayMode:
                StopPlayMode();
                return false;
            case EditorCloseAction::ShowPendingAction:
                show_project_panel_ = true;
                return false;
            case EditorCloseAction::ShowDirtyMaterialDraft:
                BlockDirtyMaterialAssetPreview("closing the editor", true);
                return false;
            case EditorCloseAction::RequestDirtyExit:
                RequestProjectAction(ProjectAction::Exit);
                return false;
            case EditorCloseAction::CloseNow:
                return true;
            }
            return false;
        });

    AddLog("Info", "Leisure Editor shell initialized");
    AddLog("Info", "Default edit scene created");
    return true;
}

bool EditorApp::CreateDefaultScene() {
    document_ = EditorDocument::CreateDefault();
    command_stack_.Clear();
    selected_entity_id_ = "preview-cube";
    ResetEditorCameraFromDocument();
    return RebuildRuntimeScene();
}

bool EditorApp::RebuildRuntimeScene() {
    std::string error;
    SceneRuntimeBridgeContext context;
    context.scene = engine_.GetScene();
    context.assets = engine_.GetRenderAssets();
    context.physics_world =
        (physics_preview_enabled_ || play_session_.IsInPlayMode()) ?
            engine_.GetPhysicsWorld() : nullptr;
    context.editor_camera = &editor_camera_;
    if (!runtime_bridge_.Rebuild(document_, context, &error)) {
        AddLog("Error", error.empty() ? "Failed to rebuild runtime scene" :
            error);
        return false;
    }

    if (Scene* scene = engine_.GetScene()) {
        scene->SetEnvironment(RenderEnvironment{});
    }
    const EditorEnvironmentData& environment = document_.GetEnvironment();
    if (environment.enabled && !environment.path.empty()) {
        if (ResourceManager* resources = engine_.GetResourceManager()) {
            const ResourceLocation resolution =
                resources->Locate(environment.path);
            if (!resolution.IsValid() ||
                (!resolution.exists &&
                 !RegularFileExists(resolution.physical_path))) {
                AddLog("Error", "Missing " +
                    BuildEnvironmentAssetDiagnostic(
                        *resources, environment.path));
                return false;
            }
        }
        if (!engine_.LoadEnvironmentMap(
                environment.path, environment.cube_face_size,
                environment.intensity, environment.show_skybox)) {
            if (ResourceManager* resources = engine_.GetResourceManager()) {
                AddLog("Error", "Failed to load " +
                    BuildEnvironmentAssetDiagnostic(
                        *resources, environment.path));
            } else {
                AddLog("Error", "Failed to load environment: " +
                    environment.path);
            }
            return false;
        }
    }

    if (!document_.ContainsEntity(selected_entity_id_)) {
        const auto& entities = document_.GetEntities();
        selected_entity_id_ =
            entities.empty() ? EditorEntityId{} : entities.front().id;
    }
    if (viewport_scene_camera_preview_enabled_ &&
        !SyncEditorCameraToSceneCamera()) {
        viewport_scene_camera_preview_enabled_ = false;
        AddLog("Warn", "Scene camera preview disabled: no active camera");
    }
    return true;
}

bool EditorApp::SaveScene() {
    if (!EnsureEditMode("saving scenes")) {
        return false;
    }

    SceneSaveResult result =
        scene_serializer_.Save(current_scene_path_, document_);
    if (!result.success) {
        SetProjectStatus(
            "Error", result.error.empty() ? "Failed to save scene" :
            result.error);
        return false;
    }
    document_.SetDirty(false);
    project_.last_open_scene =
        MakeProjectRelativePath(project_root_, current_scene_path_);
    if (!SaveProjectFile()) {
        return false;
    }
    SetProjectStatus("Info", "Saved scene: " + current_scene_path_.string());
    return true;
}

bool EditorApp::LoadScene() {
    if (!EnsureEditMode("loading scenes")) {
        return false;
    }

    SceneLoadResult result = scene_serializer_.Load(current_scene_path_);
    if (!result.success) {
        SetProjectStatus(
            "Error", result.error.empty() ? "Failed to load scene" :
            result.error);
        return false;
    }
    document_ = std::move(result.document);
    command_stack_.Clear();
    selected_entity_id_.clear();
    if (!document_.GetEntities().empty()) {
        selected_entity_id_ = document_.GetEntities().front().id;
    }
    ResetEditorCameraFromDocument();
    if (!RebuildRuntimeScene()) {
        return false;
    }
    project_.last_open_scene =
        MakeProjectRelativePath(project_root_, current_scene_path_);
    if (!SaveProjectFile()) {
        return false;
    }
    SetProjectStatus(
        result.used_backup ? "Warn" : "Info",
        result.used_backup ?
            "Loaded scene from backup: " + current_scene_path_.string() :
            "Loaded scene: " + current_scene_path_.string());
    return true;
}

bool EditorApp::SaveSceneAs(const std::filesystem::path& path) {
    if (!EnsureEditMode("saving scenes")) {
        return false;
    }

    if (path.empty()) {
        SetProjectStatus("Error", "Scene path is empty");
        return false;
    }
    current_scene_path_ = path.is_absolute() ?
        path.lexically_normal() :
        (project_root_ / path).lexically_normal();
    scene_path_input_ = PathInputString(current_scene_path_);
    return SaveScene();
}

bool EditorApp::ConfigureProjectRoot(
    const std::filesystem::path& root, bool create_missing_directories) {
    const std::filesystem::path normalized_root =
        NormalizeProjectRootInput(root);
    EditorProject project = EditorProject::CreateDefault(normalized_root);
    return ConfigureProject(std::move(project), create_missing_directories);
}

bool EditorApp::ConfigureProject(
    EditorProject project, bool create_missing_directories) {
    if (project.root.empty()) {
        SetProjectStatus("Error", "Project root is empty");
        return false;
    }

    std::filesystem::path normalized_root =
        NormalizeProjectRootInput(project.root);
    std::error_code error;
    if (create_missing_directories) {
        std::filesystem::create_directories(normalized_root, error);
        if (error) {
            SetProjectStatus(
                "Error", "Failed to create project root: " +
                error.message());
            return false;
        }
    }

    if (!std::filesystem::exists(normalized_root, error) ||
        !std::filesystem::is_directory(normalized_root, error)) {
        SetProjectStatus(
            "Error", "Project root is not a directory: " +
            normalized_root.string());
        return false;
    }

    if (project.name.empty()) {
        project.name = ProjectNameForRoot(normalized_root);
    }
    if (project.asset_root.empty()) {
        project.asset_root = "assets";
    }
    if (project.startup_scene.empty()) {
        project.startup_scene = "editor_scene.lescene";
    }
    if (project.last_open_scene.empty()) {
        project.last_open_scene = project.startup_scene;
    }

    project.root = normalized_root;
    project_ = std::move(project);
    project_root_ = project_.root;
    project_name_ = project_.name;
    asset_root_ = ResolveProjectPath(project_root_, project_.asset_root);
    current_scene_path_ =
        ResolveProjectPath(project_root_, project_.last_open_scene);
    if (create_missing_directories) {
        std::filesystem::create_directories(asset_root_, error);
        if (error) {
            SetProjectStatus(
                "Error", "Failed to create asset root: " +
                error.message());
            return false;
        }
    }
    UpdateProjectInputs();

    if (ResourceLocator* locator = engine_.GetResourceLocator()) {
        std::string mount_error;
        if (!locator->SetMount(
                {"game", asset_root_, ResourceMountAccess::ReadOnly},
                &mount_error)) {
            SetProjectStatus("Error", "Failed to mount project assets: " +
                                          mount_error);
            return false;
        }
    }
    if (ResourceManager* resources = engine_.GetResourceManager()) {
        resources->ClearCache();
    }
    if (RenderAssetManager* assets = engine_.GetRenderAssets()) {
        assets->ClearHandleCache();
    }
    asset_preview_cache_.Clear();
    selected_asset_directory_.clear();
    selected_asset_path_.clear();
    ResetAssetPreview();
    ResetAssetValidation();
    RefreshAssets();
    AddRecentProject(project_root_);
    return true;
}

bool EditorApp::SaveProjectFile(bool log_success) {
    if (project_root_.empty()) {
        SetProjectStatus("Error", "Project root is empty");
        return false;
    }
    project_.root = project_root_;
    if (project_.name.empty()) {
        project_.name = ProjectNameForRoot(project_root_);
    }
    project_.asset_root = MakeProjectRelativePath(project_root_, asset_root_);
    if (project_.startup_scene.empty()) {
        project_.startup_scene = "editor_scene.lescene";
    }
    project_.last_open_scene =
        MakeProjectRelativePath(project_root_, current_scene_path_);

    ProjectSaveResult result = project_serializer_.Save(
        EditorProjectFilePath(project_root_), project_);
    if (!result.success) {
        SetProjectStatus(
            "Error", result.error.empty() ?
            "Failed to save project file" : result.error);
        return false;
    }
    if (log_success) {
        SetProjectStatus(
            "Info", "Saved project file: " +
            EditorProjectFilePath(project_root_).string());
    }
    return true;
}

bool EditorApp::NewProject(const std::filesystem::path& root) {
    if (!EnsureEditMode("creating projects")) {
        return false;
    }

    if (!ConfigureProjectRoot(root, true)) {
        return false;
    }
    if (!CreateDefaultScene()) {
        return false;
    }
    document_.SetName(project_.name);
    if (!SaveScene()) {
        return false;
    }
    if (!SaveProjectFile(true)) {
        return false;
    }
    SetProjectStatus("Info", "Created project: " + project_root_.string());
    return true;
}

bool EditorApp::OpenProject(const std::filesystem::path& root) {
    if (!EnsureEditMode("opening projects")) {
        return false;
    }

    const std::filesystem::path normalized_root =
        NormalizeProjectRootInput(root);
    const std::filesystem::path project_file =
        EditorProjectFilePath(normalized_root);
    EditorProject project = EditorProject::CreateDefault(normalized_root);
    if (std::filesystem::exists(project_file)) {
        ProjectLoadResult result = project_serializer_.Load(project_file);
        if (!result.success) {
            SetProjectStatus(
                "Error", result.error.empty() ?
                "Failed to load project file" : result.error);
            return false;
        }
        project = std::move(result.project);
        if (result.used_backup) {
            SetProjectStatus("Warn", "Loaded project file from backup");
        }
    } else {
        SetProjectStatus(
            "Warn",
            "Project has no .leisureproject; using default project settings");
    }

    if (!ConfigureProject(std::move(project), false)) {
        return false;
    }
    if (std::filesystem::exists(current_scene_path_)) {
        return LoadScene();
    }

    if (!CreateDefaultScene()) {
        return false;
    }
    document_.SetName(project_.name);
    document_.SetDirty(true);
    SetProjectStatus(
        "Warn", "Project scene does not exist; created an unsaved default scene");
    return true;
}

void EditorApp::UpdateProjectInputs() {
    project_root_input_ = PathInputString(project_root_);
    scene_path_input_ = PathInputString(current_scene_path_);
}

std::filesystem::path EditorApp::EditorSettingsPath() const {
    return user_data_root_ / "editor_settings.json";
}

void EditorApp::LoadEditorSettings() {
    const std::filesystem::path settings_path = EditorSettingsPath();
    std::error_code error;
    if (!std::filesystem::exists(settings_path, error)) {
        return;
    }

    EditorSettingsSerializer serializer;
    EditorSettingsLoadResult result = serializer.Load(settings_path);
    if (!result.success) {
        AddLog("Warn", "Failed to load editor settings: " + result.error);
        return;
    }

    recent_projects_ = std::move(result.settings.recent_projects);

    if (result.used_backup) {
        AddLog("Warn", "Loaded editor settings from backup");
    }
}

void EditorApp::SaveEditorSettings() {
    EditorSettings settings;
    settings.recent_projects = recent_projects_;
    EditorSettingsSerializer serializer;
    const EditorSettingsSaveResult result =
        serializer.Save(EditorSettingsPath(), settings);
    if (!result.success) {
        AddLog("Warn", "Failed to save editor settings: " + result.error);
    }
}

void EditorApp::AddRecentProject(const std::filesystem::path& root) {
    const std::vector<std::string> before = recent_projects_;
    AddRecentProjectPath(&recent_projects_, root, kMaxEditorRecentProjects);
    if (recent_projects_ == before) {
        return;
    }
    SaveEditorSettings();
}

void EditorApp::RemoveRecentProject(const std::filesystem::path& root) {
    const std::vector<std::string> before = recent_projects_;
    RemoveRecentProjectPath(&recent_projects_, root);
    if (recent_projects_ == before) {
        return;
    }
    SaveEditorSettings();
    SetProjectStatus("Info", "Removed recent project: " +
        NormalizeRecentProjectPath(root));
}

void EditorApp::ClearRecentProjects() {
    if (recent_projects_.empty()) {
        return;
    }
    recent_projects_.clear();
    SaveEditorSettings();
    SetProjectStatus("Info", "Cleared recent projects");
}

void EditorApp::RequestProjectAction(
    ProjectAction action, std::filesystem::path root,
    std::filesystem::path scene_path) {
    if (!play_session_.IsEditing()) {
        AddLog(
            "Warn", "Stop Play Mode before project or scene actions");
        show_project_panel_ = true;
        return;
    }
    if (BlockDirtyMaterialAssetPreview(
            DirtyMaterialProjectActionText(action), true)) {
        return;
    }

    ProjectActionRequest request{
        .action = action,
        .project_root = std::move(root),
        .scene_path = std::move(scene_path),
    };
    const ProjectActionDecision decision =
        project_action_guard_.Request(request, document_.IsDirty());
    if (decision == ProjectActionDecision::Ignored) {
        return;
    }
    if (decision == ProjectActionDecision::Deferred) {
        show_project_panel_ = true;
        const ProjectActionRequest& pending =
            project_action_guard_.GetPendingAction();
        SetProjectStatus(
            "Warn", std::string("Unsaved changes before ") +
            std::string(ProjectActionLabel(pending.action)));
        return;
    }
    ExecuteProjectAction(request);
}

void EditorApp::ExecuteProjectAction(
    const ProjectActionRequest& request) {
    ExecuteProjectAction(
        request.action, request.project_root, request.scene_path);
}

void EditorApp::ExecuteProjectAction(
    ProjectAction action, const std::filesystem::path& root,
    const std::filesystem::path& scene_path) {
    switch (action) {
    case ProjectAction::NewScene:
        if (CreateDefaultScene()) {
            SetProjectStatus("Info", "Created a new editor scene");
        }
        break;
    case ProjectAction::LoadScene:
        if (!scene_path.empty()) {
            current_scene_path_ = scene_path.is_absolute() ?
                scene_path.lexically_normal() :
                (project_root_ / scene_path).lexically_normal();
            scene_path_input_ = PathInputString(current_scene_path_);
        }
        LoadScene();
        break;
    case ProjectAction::NewProject:
        NewProject(root);
        break;
    case ProjectAction::OpenProject:
        OpenProject(root);
        break;
    case ProjectAction::Exit:
        engine_.RequestShutdown();
        break;
    case ProjectAction::None:
        break;
    }
}

void EditorApp::ConfirmPendingProjectAction(bool save_first) {
    if (!project_action_guard_.HasPendingAction()) {
        return;
    }
    const ProjectActionRequest& pending_request =
        project_action_guard_.GetPendingAction();
    if (BlockDirtyMaterialAssetPreview(
            DirtyMaterialProjectActionText(pending_request.action), true)) {
        return;
    }
    ProjectActionRequest request =
        project_action_guard_.ConsumePendingAction();

    if (save_first && !SaveScene()) {
        project_action_guard_.RestorePendingAction(std::move(request));
        return;
    }
    ExecuteProjectAction(request);
}

void EditorApp::ResetEditorCameraFromDocument() {
    const Vec3 target(0.0f, 0.4f, 0.0f);

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 2.2f, 6.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 500.0f;
    if (viewport_render_width_ > 0 && viewport_render_height_ > 0) {
        camera_config.aspect_ratio =
            static_cast<float>(viewport_render_width_) /
            static_cast<float>(viewport_render_height_);
    }
    if (const EditorEntity* camera_entity =
            document_.FindEntity("editor-camera")) {
        camera_config.position = camera_entity->transform.position;
        if (camera_entity->has_camera) {
            camera_config.type =
                camera_entity->camera.projection ==
                    EditorCameraProjection::Orthographic ?
                CameraType::Orthographic : CameraType::Perspective;
            camera_config.fov = camera_entity->camera.fov;
            camera_config.ortho_size =
                camera_entity->camera.orthographic_size;
            camera_config.near_plane = camera_entity->camera.near_plane;
            camera_config.far_plane = camera_entity->camera.far_plane;
        }
    }

    editor_camera_.SetConfig(camera_config);
    editor_camera_.LookAt(target);

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.move_speed = 5.0f;
    controller_config.look_sensitivity = 0.006f;
    controller_config.zoom_sensitivity = 0.8f;
    controller_config.min_distance = 0.25f;
    controller_config.max_distance = 250.0f;
    editor_camera_controller_.SetCamera(nullptr);
    editor_camera_controller_.SetConfig(controller_config);
    editor_camera_controller_.SetTarget(target);
    editor_camera_controller_.SetDistance(
        std::max(0.25f, Length(target - editor_camera_.GetPosition())));
    editor_camera_controller_.SetCamera(&editor_camera_);
}

const EditorEntity* EditorApp::GetActiveSceneCameraEntity() const {
    const EditorEntityId& camera_id = document_.GetActiveCameraId();
    if (camera_id.empty()) {
        return nullptr;
    }
    const EditorEntity* entity = document_.FindEntity(camera_id);
    return entity && entity->has_camera ? entity : nullptr;
}

bool EditorApp::ApplyCameraEntityToEditorCamera(
    const EditorEntity& entity) {
    if (!entity.has_camera) {
        return false;
    }

    const Mat4 world = BuildEditorWorldMatrix(document_, entity);
    const Vec3 position = Vec3(world[3]);
    Vec3 forward = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 0.0f, -1.0f, 0.0f)),
        Vec3(0.0f, 0.0f, -1.0f));
    Vec3 up = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 1.0f, 0.0f, 0.0f)),
        Vec3(0.0f, 1.0f, 0.0f));
    if (Length(Cross(forward, up)) <= 0.0001f) {
        up = std::abs(forward.y) < 0.95f ?
            Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
    }

    Camera::Config camera_config = editor_camera_.GetConfig();
    camera_config.position = position;
    camera_config.type =
        entity.camera.projection == EditorCameraProjection::Orthographic ?
        CameraType::Orthographic : CameraType::Perspective;
    camera_config.fov = entity.camera.fov;
    camera_config.ortho_size = entity.camera.orthographic_size;
    camera_config.near_plane = entity.camera.near_plane;
    camera_config.far_plane = entity.camera.far_plane;
    if (viewport_render_width_ > 0 && viewport_render_height_ > 0) {
        camera_config.aspect_ratio =
            static_cast<float>(viewport_render_width_) /
            static_cast<float>(viewport_render_height_);
    }

    editor_camera_.SetConfig(camera_config);
    editor_camera_.SetPosition(position);
    editor_camera_.LookAt(position + forward, up);

    const float preview_distance = 5.0f;
    CameraController::Config controller_config =
        editor_camera_controller_.GetConfig();
    controller_config.mode = CameraControlMode::Orbit;
    editor_camera_controller_.SetCamera(nullptr);
    editor_camera_controller_.SetConfig(controller_config);
    editor_camera_controller_.SetTarget(
        editor_camera_.GetPosition() +
        editor_camera_.GetForward() * preview_distance);
    editor_camera_controller_.SetDistance(preview_distance);
    editor_camera_controller_.SetCamera(&editor_camera_);
    return true;
}

bool EditorApp::SyncEditorCameraToSceneCamera() {
    const EditorEntity* camera = GetActiveSceneCameraEntity();
    return camera ? ApplyCameraEntityToEditorCamera(*camera) : false;
}

void EditorApp::UseCameraEntityAsPreviewCamera(
    const EditorEntity& entity) {
    if (ApplyCameraEntityToEditorCamera(entity)) {
        AddLog("Info", "Viewport camera set from: " + entity.name);
    }
}

bool EditorApp::MatchCameraEntityToViewportCamera(std::string_view id) {
    const EditorEntity* entity = document_.FindEntity(id);
    if (!entity || !entity->has_camera) {
        return false;
    }

    const EditorEntityId entity_id = entity->id;
    const std::string entity_name = entity->name;
    const EditorTransformData transform =
        CameraToEditorLocalTransform(document_, *entity, editor_camera_);
    EditorCameraComponentData camera = entity->camera;
    const Camera::Config& viewport_camera = editor_camera_.GetConfig();
    camera.projection =
        viewport_camera.type == CameraType::Orthographic ?
        EditorCameraProjection::Orthographic :
        EditorCameraProjection::Perspective;
    camera.fov = viewport_camera.fov;
    camera.orthographic_size = viewport_camera.ortho_size;
    camera.near_plane = viewport_camera.near_plane;
    camera.far_plane = viewport_camera.far_plane;

    ApplyDocumentEditWithRuntimeSync(
        "Match Camera To Viewport",
        [this, entity_id, transform, camera]() {
            return document_.SetEntityTransform(entity_id, transform) &&
                document_.SetCameraComponent(entity_id, camera);
        },
        [this, entity_id]() {
            return SyncRuntimeEntityBasics(entity_id) &&
                SyncRuntimeEntityCamera(entity_id);
        });
    AddLog("Info", "Matched camera to viewport: " + entity_name);
    return true;
}

bool EditorApp::FrameSelectedEntity() {
    const EditorEntity* entity = document_.FindEntity(selected_entity_id_);
    if (!entity) {
        AddLog("Warn", "Frame Selection needs a selected entity");
        return false;
    }
    if (!entity->has_mesh) {
        AddLog("Warn", "Selected entity has no mesh bounds to frame");
        return false;
    }

    EditorLocalBounds local_bounds;
    if (!GetEntityMeshLocalBounds(*entity, &local_bounds)) {
        AddLog("Warn", "Selected mesh has no editor bounds to frame");
        return false;
    }

    EditorWorldBounds world_bounds;
    if (!ComputeEditorWorldBounds(
            BuildEditorWorldMatrix(document_, *entity), local_bounds,
            &world_bounds)) {
        AddLog("Warn", "Selected mesh bounds are too small to frame");
        return false;
    }

    Camera::Config camera_config = editor_camera_.GetConfig();
    if (viewport_render_width_ > 0 && viewport_render_height_ > 0) {
        camera_config.aspect_ratio =
            static_cast<float>(viewport_render_width_) /
            static_cast<float>(viewport_render_height_);
    }

    const float frame_distance = ComputeEditorFrameDistance(
        world_bounds.radius, camera_config.fov, camera_config.aspect_ratio);
    const Vec3 forward = NormalizeOrDefault(
        editor_camera_.GetForward(), Vec3(0.0f, -0.25f, -1.0f));
    camera_config.position = world_bounds.center - forward * frame_distance;

    editor_camera_.SetConfig(camera_config);
    editor_camera_.LookAt(world_bounds.center);

    CameraController::Config controller_config =
        editor_camera_controller_.GetConfig();
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.max_distance =
        std::max(controller_config.max_distance, frame_distance * 2.0f);
    editor_camera_controller_.SetCamera(nullptr);
    editor_camera_controller_.SetConfig(controller_config);
    editor_camera_controller_.SetTarget(world_bounds.center);
    editor_camera_controller_.SetDistance(frame_distance);
    editor_camera_controller_.SetCamera(&editor_camera_);

    if (viewport_scene_camera_preview_enabled_) {
        viewport_scene_camera_preview_enabled_ = false;
        AddLog("Info", "Viewport returned to editor camera controls");
    }
    AddLog("Info", "Framed selection: " + entity->name);
    return true;
}

bool EditorApp::GetEntityMeshLocalBounds(
    const EditorEntity& entity, EditorLocalBounds* bounds) const {
    if (!bounds || !entity.has_mesh) {
        return false;
    }

    if (entity.mesh.kind == "gltf" && !entity.mesh.path.empty()) {
        if (ResourceManager* resources = engine_.GetResourceManager()) {
            const std::filesystem::path resolved =
                resources->ResolvePhysicalPath(entity.mesh.path);
            if (RegularFileExists(resolved)) {
                const GLTFModelResourceHandle model_handle =
                    resources->LoadGLTF(entity.mesh.path);
                const GLTFModel* model =
                    resources->GetGLTFModel(model_handle);
                if (model && model->HasBounds()) {
                    const ResourceBounds& model_bounds =
                        model->GetBounds();
                    bounds->min = model_bounds.min;
                    bounds->max = model_bounds.max;
                    return true;
                }
            }
        }
    }

    return GetEditorMeshLocalBounds(entity.mesh, bounds);
}

bool EditorApp::StartPlayMode() {
    if (play_session_.IsInPlayMode()) {
        return true;
    }
    if (project_action_guard_.HasPendingAction()) {
        show_project_panel_ = true;
        AddLog("Warn", "Resolve the pending project action before Play");
        return false;
    }

    FinishTranslateGizmoDrag();
    FinishCameraGizmoDrag();
    FinishLightGizmoDrag();
    if (!play_session_.Begin(MakeSnapshot())) {
        AddLog("Warn", "Play Mode is already active");
        return false;
    }
    engine_.SetPhysicsPaused(false);

    if (!RebuildRuntimeScene()) {
        engine_.SetPhysicsPaused(false);
        play_session_.Cancel();
        RebuildRuntimeScene();
        AddLog("Error", "Failed to enter Play Mode");
        return false;
    }

    AddLog("Info", "Entered Play Mode");
    return true;
}

bool EditorApp::PausePlayMode() {
    if (!play_session_.Pause()) {
        return false;
    }

    engine_.SetPhysicsPaused(true);
    AddLog("Info", "Paused Play Mode physics");
    return true;
}

bool EditorApp::ResumePlayMode() {
    if (!play_session_.Resume()) {
        return false;
    }

    engine_.SetPhysicsPaused(false);
    AddLog("Info", "Resumed Play Mode physics");
    return true;
}

bool EditorApp::StepPausedPlayMode() {
    if (!play_session_.IsPaused()) {
        return false;
    }

    engine_.StepPhysicsOnce();
    AddLog("Info", "Stepped Play Mode physics once");
    return true;
}

bool EditorApp::StopPlayMode() {
    if (!play_session_.IsInPlayMode()) {
        return false;
    }

    FinishTranslateGizmoDrag();
    FinishCameraGizmoDrag();
    FinishLightGizmoDrag();
    if (!play_session_.Stop(&document_, &selected_entity_id_)) {
        AddLog("Warn", "Play Mode has no edit snapshot to restore");
        return false;
    }
    engine_.SetPhysicsPaused(false);

    const bool rebuilt = RebuildRuntimeScene();
    AddLog(
        rebuilt ? "Info" : "Error",
        rebuilt ? "Stopped Play Mode and restored edit scene" :
            "Stopped Play Mode, but failed to rebuild edit scene");
    return rebuilt;
}

bool EditorApp::EnsureEditMode(std::string_view action) {
    if (play_session_.IsEditing()) {
        return true;
    }

    AddLog("Warn", "Stop Play Mode before " + std::string(action));
    return false;
}

bool EditorApp::SyncRuntimeEntityBasics(const EditorEntityId& id) {
    if (id.empty()) {
        return false;
    }

    const EditorEntity* entity = document_.FindEntity(id);
    if (!entity || !runtime_bridge_.SyncEntityBasics(*entity)) {
        return false;
    }

    if (viewport_scene_camera_preview_enabled_ &&
        id == document_.GetActiveCameraId() &&
        !SyncEditorCameraToSceneCamera()) {
        viewport_scene_camera_preview_enabled_ = false;
        AddLog("Warn", "Scene camera preview disabled: no active camera");
    }
    return true;
}

bool EditorApp::SyncRuntimeEntityParent(const EditorEntityId& id) {
    if (id.empty()) {
        return false;
    }

    const EditorEntity* entity = document_.FindEntity(id);
    if (!entity || !runtime_bridge_.SyncEntityParent(*entity)) {
        return false;
    }

    if (viewport_scene_camera_preview_enabled_ &&
        !SyncEditorCameraToSceneCamera()) {
        viewport_scene_camera_preview_enabled_ = false;
        AddLog("Warn", "Scene camera preview disabled: no active camera");
    }
    return true;
}

bool EditorApp::SyncRuntimeEntityCamera(const EditorEntityId& id) {
    if (id.empty()) {
        return false;
    }

    const EditorEntity* entity = document_.FindEntity(id);
    if (!entity || !runtime_bridge_.SyncEntityCamera(*entity)) {
        return false;
    }

    if (viewport_scene_camera_preview_enabled_ &&
        id == document_.GetActiveCameraId() &&
        !SyncEditorCameraToSceneCamera()) {
        viewport_scene_camera_preview_enabled_ = false;
        AddLog("Warn", "Scene camera preview disabled: no active camera");
    }
    return true;
}

bool EditorApp::SyncRuntimeEntityLight(const EditorEntityId& id) {
    if (id.empty()) {
        return false;
    }

    const EditorEntity* entity = document_.FindEntity(id);
    return entity && runtime_bridge_.SyncEntityLight(*entity);
}

bool EditorApp::SyncRuntimeEntityMeshMaterial(const EditorEntityId& id) {
    if (id.empty()) {
        return false;
    }

    const EditorEntity* entity = document_.FindEntity(id);
    return entity && runtime_bridge_.SyncEntityMeshMaterial(*entity);
}

void EditorApp::ApplyEditorDocumentEdit(
    std::string name, const std::function<bool()>& edit) {
    ApplyEditorDocumentEdit(std::move(name), std::string{}, edit);
}

void EditorApp::ApplyEditorDocumentEdit(
    std::string name, std::string merge_key,
    const std::function<bool()>& edit) {
    if (!EnsureEditMode("editing the scene")) {
        return;
    }
    if (!edit) {
        return;
    }

    EditorStateSnapshot before = MakeSnapshot();
    if (!edit()) {
        return;
    }
    EditorStateSnapshot after = MakeSnapshot();
    command_stack_.PushOrMerge(
        std::move(name), std::move(merge_key),
        std::move(before), std::move(after));
}

void EditorApp::ApplyDocumentEditWithRuntimeSync(
    std::string name, const std::function<bool()>& edit,
    const std::function<bool()>& sync_runtime) {
    ApplyDocumentEditWithRuntimeSync(
        std::move(name), std::string{}, edit, sync_runtime);
}

void EditorApp::ApplyDocumentEditWithRuntimeSync(
    std::string name, std::string merge_key,
    const std::function<bool()>& edit,
    const std::function<bool()>& sync_runtime) {
    if (!EnsureEditMode("editing the scene")) {
        return;
    }
    if (!edit) {
        return;
    }

    EditorStateSnapshot before = MakeSnapshot();
    if (!edit()) {
        return;
    }
    EditorStateSnapshot after = MakeSnapshot();
    command_stack_.PushOrMerge(
        std::move(name), std::move(merge_key),
        std::move(before), std::move(after));
    if (!sync_runtime || !sync_runtime()) {
        RebuildRuntimeScene();
    }
}

void EditorApp::ApplyDocumentEdit(
    std::string name, const std::function<bool()>& edit) {
    ApplyDocumentEditWithRuntimeSync(std::move(name), edit, {});
}

void EditorApp::ApplyDocumentEdit(
    std::string name, const std::function<bool()>& edit,
    EditorEntityId sync_basic_entity_id) {
    ApplyDocumentEditWithRuntimeSync(
        std::move(name), edit,
        [this, sync_basic_entity_id = std::move(sync_basic_entity_id)]() {
            return SyncRuntimeEntityBasics(sync_basic_entity_id);
        });
}

void EditorApp::HandleEditorCameraInput(float delta_time) {
    InputSystem* input = engine_.GetInputSystem();
    if (!input) {
        return;
    }
    const IKeyboardDevice* keyboard = input->GetKeyboard();
    const IMouseDevice* mouse = input->GetMouse();
    if (!keyboard || !mouse) {
        return;
    }

    const bool alt_down =
        keyboard->IsKeyDown(KeyCode::LeftAlt) ||
        keyboard->IsKeyDown(KeyCode::RightAlt);
    const bool left_down = mouse->IsButtonDown(MouseButton::Left);
    const bool middle_down = mouse->IsButtonDown(MouseButton::Middle);
    const bool right_down = mouse->IsButtonDown(MouseButton::Right);
    const bool translate_gizmo_consumed_input = HandleTranslateGizmoInput();
    const bool camera_gizmo_consumed_input =
        !translate_gizmo_consumed_input && HandleCameraGizmoDragInput();
    const bool light_gizmo_consumed_input =
        !translate_gizmo_consumed_input && !camera_gizmo_consumed_input &&
        HandleLightGizmoDragInput();
    const bool gizmo_consumed_input =
        translate_gizmo_consumed_input || camera_gizmo_consumed_input ||
        light_gizmo_consumed_input;
    const bool can_hover_overlay =
        !gizmo_consumed_input && viewport_image_hovered_;
    hovered_camera_gizmo_entity_id_ =
        can_hover_overlay ?
            PickViewportCameraGizmo(viewport_mouse_position_) :
            EditorEntityId{};
    hovered_light_gizmo_entity_id_ =
        can_hover_overlay && hovered_camera_gizmo_entity_id_.empty() ?
            PickViewportLightGizmo(viewport_mouse_position_) :
            EditorEntityId{};
    auto pick_viewport_entity = [this, alt_down]() {
        if (viewport_image_left_clicked_ && !alt_down) {
            const EditorEntityId picked =
                PickViewportEntity(
                    viewport_mouse_uv_, viewport_mouse_position_);
            if (selected_entity_id_ != picked) {
                selected_entity_id_ = picked;
                if (!picked.empty()) {
                    if (const EditorEntity* entity =
                            document_.FindEntity(picked)) {
                        AddLog("Info", "Selected entity: " + entity->name);
                    }
                }
            }
        }
    };

    if (viewport_scene_camera_preview_enabled_) {
        if (!gizmo_consumed_input) {
            pick_viewport_entity();
        }
        if (!SyncEditorCameraToSceneCamera()) {
            viewport_scene_camera_preview_enabled_ = false;
            AddLog(
                "Warn", "Scene camera preview disabled: no active camera");
        }
        viewport_camera_dragging_ = false;
        return;
    }

    const bool camera_button_down =
        alt_down && (left_down || middle_down || right_down);
    if (!gizmo_consumed_input) {
        pick_viewport_entity();
    }

    if (camera_button_down && viewport_image_active_ &&
        !gizmo_consumed_input) {
        viewport_camera_dragging_ = true;
    }
    if (!camera_button_down || gizmo_consumed_input) {
        viewport_camera_dragging_ = false;
    }

    if (viewport_camera_dragging_) {
        const Vec2 delta = mouse->GetDelta();
        if (left_down) {
            editor_camera_controller_.ProcessMouseMovement(
                delta.x, -delta.y);
        } else if (middle_down || right_down) {
            const float pan_scale =
                std::max(0.01f, editor_camera_controller_.GetDistance()) *
                0.0015f;
            const Vec3 target =
                editor_camera_controller_.GetTarget() -
                editor_camera_.GetRight() * delta.x * pan_scale +
                editor_camera_.GetUp() * delta.y * pan_scale;
            editor_camera_controller_.SetTarget(target);
        }
    }

    if (viewport_image_hovered_) {
        const Vec2 scroll = mouse->GetScrollDelta();
        if (scroll.y != 0.0f) {
            editor_camera_controller_.ProcessScroll(scroll.y);
        }
    }

    ToolUI* tool_ui = engine_.GetToolUI();
    const bool keyboard_captured =
        tool_ui && tool_ui->WantsKeyboardCapture();
    const bool shortcut_modifier_down =
        keyboard->IsKeyDown(KeyCode::LeftControl) ||
        keyboard->IsKeyDown(KeyCode::RightControl) ||
        keyboard->IsKeyDown(KeyCode::LeftSuper) ||
        keyboard->IsKeyDown(KeyCode::RightSuper);
    const bool keyboard_navigation =
        viewport_window_focused_ && !keyboard_captured &&
        !shortcut_modifier_down;
    if (keyboard_navigation) {
        const bool shift_down =
            keyboard->IsKeyDown(KeyCode::LeftShift) ||
            keyboard->IsKeyDown(KeyCode::RightShift);
        CameraController::Config config =
            editor_camera_controller_.GetConfig();
        config.move_speed = shift_down ? 14.0f : 5.0f;
        editor_camera_controller_.SetConfig(config);
        editor_camera_controller_.ProcessKeyboard(
            keyboard->IsKeyDown(KeyCode::W),
            keyboard->IsKeyDown(KeyCode::S),
            keyboard->IsKeyDown(KeyCode::A),
            keyboard->IsKeyDown(KeyCode::D),
            keyboard->IsKeyDown(KeyCode::E),
            keyboard->IsKeyDown(KeyCode::Q));
    } else {
        editor_camera_controller_.ProcessKeyboard(
            false, false, false, false, false, false);
    }
    editor_camera_controller_.Update(delta_time);
}

bool EditorApp::BuildSelectedTranslateGizmo(
    EditorTranslateGizmoDesc* gizmo) const {
    if (!gizmo || selected_entity_id_.empty()) {
        return false;
    }
    const EditorEntity* entity = document_.FindEntity(selected_entity_id_);
    if (!entity) {
        return false;
    }

    gizmo->origin = GetEditorWorldPosition(document_, *entity);
    gizmo->length =
        ComputeEditorGizmoLength(gizmo->origin, editor_camera_.GetPosition());
    gizmo->pick_radius = std::max(0.05f, gizmo->length * 0.08f);
    return true;
}

bool EditorApp::BuildSelectedTranslateGizmoScreenSegments(
    std::array<EditorTranslateGizmoScreenSegment, 3>* segments,
    Vec2* origin_screen) const {
    if (!segments) {
        return false;
    }

    EditorTranslateGizmoDesc gizmo;
    if (!BuildSelectedTranslateGizmo(&gizmo)) {
        return false;
    }

    Vec2 projected_origin;
    const Mat4 view_projection = editor_camera_.GetViewProjectionMatrix();
    if (!ProjectEditorWorldPointToViewport(
            view_projection, gizmo.origin, viewport_image_min_,
            viewport_image_max_, &projected_origin)) {
        return false;
    }
    if (origin_screen) {
        *origin_screen = projected_origin;
    }

    const std::array<EditorGizmoAxis, 3> axes = {
        EditorGizmoAxis::X,
        EditorGizmoAxis::Y,
        EditorGizmoAxis::Z,
    };
    for (size_t index = 0; index < axes.size(); ++index) {
        const EditorGizmoAxis axis = axes[index];
        EditorTranslateGizmoScreenSegment segment;
        segment.axis = axis;
        segment.from = projected_origin;

        const Vec3 end_world =
            gizmo.origin + EditorGizmoAxisVector(axis) * gizmo.length;
        Vec2 projected_end;
        segment.visible = ProjectEditorWorldPointToViewportUnclipped(
            view_projection, end_world, viewport_image_min_,
            viewport_image_max_, &projected_end);
        if (segment.visible) {
            segment.to = projected_end;
            segment.visible = ClipEditorScreenSegmentToViewport(
                viewport_image_min_, viewport_image_max_,
                &segment.from, &segment.to);
        }
        (*segments)[index] = segment;
    }
    return true;
}

bool EditorApp::HandleTranslateGizmoInput() {
    hovered_gizmo_axis_ = EditorGizmoAxis::None;
    if (!play_session_.IsEditing()) {
        return false;
    }

    InputSystem* input = engine_.GetInputSystem();
    if (!input) {
        return false;
    }
    const IMouseDevice* mouse = input->GetMouse();
    if (!mouse) {
        return false;
    }

    if (translate_gizmo_drag_.active) {
        if (!mouse->IsButtonDown(MouseButton::Left)) {
            FinishTranslateGizmoDrag();
            return true;
        }

        EditorEntity* entity =
            document_.FindEntity(translate_gizmo_drag_.entity_id);
        if (!entity) {
            FinishTranslateGizmoDrag();
            return true;
        }

        const EditorRay ray =
            BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
        float axis_parameter = translate_gizmo_drag_.start_axis_parameter;
        if (!translate_gizmo_drag_.dragging) {
            hovered_gizmo_axis_ = translate_gizmo_drag_.axis;
            if (!HasEditorGizmoDragExceededThreshold(
                    translate_gizmo_drag_.start_mouse_position,
                    viewport_mouse_position_, 4.0f)) {
                return true;
            }
            if (ProjectRayOnEditorGizmoAxis(
                    ray, translate_gizmo_drag_.start_world_position,
                    translate_gizmo_drag_.axis, &axis_parameter)) {
                translate_gizmo_drag_.start_axis_parameter = axis_parameter;
            }
            translate_gizmo_drag_.dragging = true;
        }
        if (ProjectRayOnEditorGizmoAxis(
                ray, translate_gizmo_drag_.start_world_position,
                translate_gizmo_drag_.axis, &axis_parameter)) {
            const Vec3 world_position =
                translate_gizmo_drag_.start_world_position +
                EditorGizmoAxisVector(translate_gizmo_drag_.axis) *
                    (axis_parameter -
                     translate_gizmo_drag_.start_axis_parameter);
            EditorTransformData transform = entity->transform;
            transform.position = ConvertEditorWorldPositionToLocal(
                document_, *entity, world_position);
            if (Length(transform.position - entity->transform.position) >
                0.00001f) {
                document_.SetEntityTransform(entity->id, transform);
                translate_gizmo_drag_.changed = true;
                if (!SyncRuntimeEntityBasics(entity->id)) {
                    RebuildRuntimeScene();
                }
            }
        }
        hovered_gizmo_axis_ = translate_gizmo_drag_.axis;
        return true;
    }

    if (!viewport_image_hovered_ || selected_entity_id_.empty()) {
        return false;
    }

    std::array<EditorTranslateGizmoScreenSegment, 3> segments;
    if (!BuildSelectedTranslateGizmoScreenSegments(&segments)) {
        return false;
    }

    EditorTranslateGizmoScreenHit hit;
    if (!PickEditorTranslateGizmoScreen(
            viewport_mouse_position_, segments, 7.0f, 9.0f, &hit)) {
        return false;
    }

    hovered_gizmo_axis_ = hit.axis;
    if (!viewport_image_left_clicked_) {
        return false;
    }

    EditorEntity* entity = document_.FindEntity(selected_entity_id_);
    if (!entity) {
        return false;
    }

    EditorTranslateGizmoDesc gizmo;
    if (!BuildSelectedTranslateGizmo(&gizmo)) {
        return true;
    }

    const EditorRay ray =
        BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
    float start_axis_parameter = 0.0f;
    if (!ProjectRayOnEditorGizmoAxis(
            ray, gizmo.origin, hit.axis, &start_axis_parameter)) {
        return true;
    }

    translate_gizmo_drag_ = TranslateGizmoDragState{};
    translate_gizmo_drag_.active = true;
    translate_gizmo_drag_.entity_id = entity->id;
    translate_gizmo_drag_.axis = hit.axis;
    translate_gizmo_drag_.start_world_position = gizmo.origin;
    translate_gizmo_drag_.start_axis_parameter = start_axis_parameter;
    translate_gizmo_drag_.start_mouse_position = viewport_mouse_position_;
    translate_gizmo_drag_.before = MakeSnapshot();
    active_gizmo_axis_ = hit.axis;
    viewport_camera_dragging_ = false;
    return true;
}

void EditorApp::FinishTranslateGizmoDrag() {
    if (!translate_gizmo_drag_.active) {
        return;
    }

    const bool changed =
        translate_gizmo_drag_.dragging && translate_gizmo_drag_.changed;
    const EditorGizmoAxis axis = translate_gizmo_drag_.axis;
    EditorStateSnapshot before = std::move(translate_gizmo_drag_.before);
    translate_gizmo_drag_ = TranslateGizmoDragState{};
    hovered_gizmo_axis_ = EditorGizmoAxis::None;
    active_gizmo_axis_ = EditorGizmoAxis::None;

    if (!changed) {
        return;
    }
    command_stack_.Push("Translate Gizmo", std::move(before),
                        MakeSnapshot());
    AddLog("Info", "Translated selection on " + GizmoAxisLabel(axis) +
        " axis");
}

bool EditorApp::HandleCameraGizmoDragInput() {
    if (!play_session_.IsEditing() ||
        viewport_scene_camera_preview_enabled_) {
        if (camera_gizmo_drag_.active) {
            FinishCameraGizmoDrag();
        }
        return false;
    }

    InputSystem* input = engine_.GetInputSystem();
    if (!input) {
        return false;
    }
    const IMouseDevice* mouse = input->GetMouse();
    if (!mouse) {
        return false;
    }

    const Vec3 plane_normal = NormalizeOrDefault(
        editor_camera_.GetForward(), Vec3(0.0f, 0.0f, -1.0f));

    if (camera_gizmo_drag_.active) {
        if (!mouse->IsButtonDown(MouseButton::Left)) {
            FinishCameraGizmoDrag();
            return true;
        }

        EditorEntity* entity =
            document_.FindEntity(camera_gizmo_drag_.entity_id);
        if (!entity) {
            FinishCameraGizmoDrag();
            return true;
        }
        const bool aiming_camera =
            camera_gizmo_drag_.mode == CameraGizmoDragMode::Aim;
        if (aiming_camera && !entity->has_camera) {
            FinishCameraGizmoDrag();
            return true;
        }

        if (!camera_gizmo_drag_.dragging) {
            hovered_camera_gizmo_entity_id_ =
                camera_gizmo_drag_.entity_id;
            if (!HasEditorGizmoDragExceededThreshold(
                    camera_gizmo_drag_.start_mouse_position,
                    viewport_mouse_position_, 4.0f)) {
                return true;
            }
            camera_gizmo_drag_.dragging = true;
        }

        const EditorRay ray =
            BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
        Vec3 plane_position;
        if (ProjectRayOnEditorPlane(
                ray, camera_gizmo_drag_.start_world_position,
                plane_normal, &plane_position)) {
            const Vec3 world_position =
                plane_position + camera_gizmo_drag_.start_hit_offset;
            if (aiming_camera) {
                const Vec3 direction =
                    world_position -
                    camera_gizmo_drag_.aim_origin_world_position;
                if (Length(direction) > 0.0001f) {
                    const Vec3 aim_direction = Normalize(direction);
                    Vec3 aim_up = camera_gizmo_drag_.aim_up_world_axis;
                    if (Length(Cross(aim_direction, aim_up)) <= 0.0001f) {
                        aim_up = std::abs(aim_direction.y) < 0.95f ?
                            Vec3(0.0f, 1.0f, 0.0f) :
                            Vec3(1.0f, 0.0f, 0.0f);
                    }
                    Camera preview_camera = editor_camera_;
                    preview_camera.SetPosition(
                        camera_gizmo_drag_.aim_origin_world_position);
                    preview_camera.LookAt(
                        camera_gizmo_drag_.aim_origin_world_position +
                            aim_direction,
                        aim_up);
                    const EditorTransformData transform =
                        CameraToEditorLocalTransform(
                            document_, *entity, preview_camera);
                    if (Length(
                            transform.rotation -
                            entity->transform.rotation) > 0.00001f) {
                        document_.SetEntityTransform(entity->id, transform);
                        camera_gizmo_drag_.changed = true;
                        selected_entity_id_ = entity->id;
                        if (!SyncRuntimeEntityBasics(entity->id)) {
                            RebuildRuntimeScene();
                        }
                    }
                }
            } else {
                EditorTransformData transform = entity->transform;
                transform.position = ConvertEditorWorldPositionToLocal(
                    document_, *entity, world_position);
                if (Length(transform.position - entity->transform.position) >
                    0.00001f) {
                    document_.SetEntityTransform(entity->id, transform);
                    camera_gizmo_drag_.changed = true;
                    selected_entity_id_ = entity->id;
                    if (!SyncRuntimeEntityBasics(entity->id)) {
                        RebuildRuntimeScene();
                    }
                }
            }
        }
        hovered_camera_gizmo_entity_id_ = camera_gizmo_drag_.entity_id;
        return true;
    }

    if (!viewport_image_hovered_ || !viewport_image_left_clicked_) {
        return false;
    }

    EditorEntityId camera_entity_id =
        PickViewportCameraOriginGizmo(viewport_mouse_position_);
    CameraGizmoDragMode mode = CameraGizmoDragMode::Position;
    if (camera_entity_id.empty()) {
        camera_entity_id =
            PickViewportCameraAimGizmo(viewport_mouse_position_);
        mode = CameraGizmoDragMode::Aim;
    }
    if (camera_entity_id.empty()) {
        return false;
    }

    EditorEntity* entity = document_.FindEntity(camera_entity_id);
    if (!entity || !entity->has_camera) {
        return false;
    }

    Vec3 world_position = GetEditorWorldPosition(document_, *entity);
    const Vec3 aim_origin_world_position = world_position;
    Vec3 aim_up_world_axis = Vec3(0.0f, 1.0f, 0.0f);
    if (mode == CameraGizmoDragMode::Aim) {
        if (!BuildCameraAimHandleWorldPosition(*entity, &world_position)) {
            return false;
        }
        const Mat4 world = BuildEditorWorldMatrix(document_, *entity);
        aim_up_world_axis = NormalizeOrDefault(
            Vec3(world * Vec4(0.0f, 1.0f, 0.0f, 0.0f)),
            Vec3(0.0f, 1.0f, 0.0f));
    }
    const EditorRay ray =
        BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
    Vec3 plane_position;
    if (!ProjectRayOnEditorPlane(
            ray, world_position, plane_normal, &plane_position)) {
        return true;
    }

    camera_gizmo_drag_ = CameraGizmoDragState{};
    camera_gizmo_drag_.active = true;
    camera_gizmo_drag_.mode = mode;
    camera_gizmo_drag_.entity_id = entity->id;
    camera_gizmo_drag_.start_world_position = world_position;
    camera_gizmo_drag_.aim_origin_world_position =
        aim_origin_world_position;
    camera_gizmo_drag_.aim_up_world_axis = aim_up_world_axis;
    camera_gizmo_drag_.start_hit_offset = world_position - plane_position;
    camera_gizmo_drag_.start_mouse_position = viewport_mouse_position_;
    camera_gizmo_drag_.before = MakeSnapshot();
    hovered_camera_gizmo_entity_id_ = entity->id;
    selected_entity_id_ = entity->id;
    viewport_camera_dragging_ = false;
    return true;
}

void EditorApp::FinishCameraGizmoDrag() {
    if (!camera_gizmo_drag_.active) {
        return;
    }

    const bool changed =
        camera_gizmo_drag_.dragging && camera_gizmo_drag_.changed;
    const EditorEntityId entity_id = camera_gizmo_drag_.entity_id;
    const CameraGizmoDragMode mode = camera_gizmo_drag_.mode;
    EditorStateSnapshot before = std::move(camera_gizmo_drag_.before);
    camera_gizmo_drag_ = CameraGizmoDragState{};

    if (!changed) {
        return;
    }
    command_stack_.Push(
        mode == CameraGizmoDragMode::Aim ? "Aim Camera Gizmo" :
            "Move Camera Gizmo",
        std::move(before), MakeSnapshot());
    if (const EditorEntity* entity = document_.FindEntity(entity_id)) {
        AddLog(
            "Info",
            std::string(
                mode == CameraGizmoDragMode::Aim ?
                    "Aimed camera: " : "Moved camera: ") +
                entity->name);
    }
}

bool EditorApp::HandleLightGizmoDragInput() {
    if (!play_session_.IsEditing()) {
        if (light_gizmo_drag_.active) {
            FinishLightGizmoDrag();
        }
        return false;
    }

    InputSystem* input = engine_.GetInputSystem();
    if (!input) {
        return false;
    }
    const IMouseDevice* mouse = input->GetMouse();
    if (!mouse) {
        return false;
    }

    const Vec3 plane_normal = NormalizeOrDefault(
        editor_camera_.GetForward(), Vec3(0.0f, 0.0f, -1.0f));

    if (light_gizmo_drag_.active) {
        if (!mouse->IsButtonDown(MouseButton::Left)) {
            FinishLightGizmoDrag();
            return true;
        }

        EditorEntity* entity =
            document_.FindEntity(light_gizmo_drag_.entity_id);
        if (!entity || !entity->has_light) {
            FinishLightGizmoDrag();
            return true;
        }
        const bool dragging_position =
            light_gizmo_drag_.mode == LightGizmoDragMode::Position;
        const bool dragging_direction =
            light_gizmo_drag_.mode == LightGizmoDragMode::Direction;
        if ((dragging_position &&
             !EditorLightUsesPosition(entity->light.type)) ||
            (dragging_direction &&
             !LightUsesDirection(entity->light.type))) {
            FinishLightGizmoDrag();
            return true;
        }

        if (!light_gizmo_drag_.dragging) {
            hovered_light_gizmo_entity_id_ = light_gizmo_drag_.entity_id;
            if (!HasEditorGizmoDragExceededThreshold(
                    light_gizmo_drag_.start_mouse_position,
                    viewport_mouse_position_, 4.0f)) {
                return true;
            }
            light_gizmo_drag_.dragging = true;
        }

        const EditorRay ray =
            BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
        Vec3 plane_position;
        if (ProjectRayOnEditorPlane(
                ray, light_gizmo_drag_.start_world_position,
                plane_normal, &plane_position)) {
            const Vec3 world_position =
                plane_position + light_gizmo_drag_.start_hit_offset;
            if (dragging_position) {
                EditorTransformData transform = entity->transform;
                transform.position = ConvertEditorWorldPositionToLocal(
                    document_, *entity, world_position);
                if (Length(transform.position - entity->transform.position) >
                    0.00001f) {
                    document_.SetEntityTransform(entity->id, transform);
                    light_gizmo_drag_.changed = true;
                    selected_entity_id_ = entity->id;
                    if (!SyncRuntimeEntityBasics(entity->id)) {
                        RebuildRuntimeScene();
                    }
                }
            } else {
                const Vec3 direction_vector =
                    world_position -
                    light_gizmo_drag_.direction_origin_world_position;
                if (Length(direction_vector) > 0.0001f) {
                    const Vec3 direction = Normalize(direction_vector);
                    if (Length(direction - entity->light.direction) >
                        0.00001f) {
                        EditorLightComponentData light = entity->light;
                        light.direction = direction;
                        if (!document_.SetLightComponent(entity->id, light)) {
                            FinishLightGizmoDrag();
                            return true;
                        }
                        light_gizmo_drag_.changed = true;
                        selected_entity_id_ = entity->id;
                        if (!SyncRuntimeEntityLight(entity->id)) {
                            RebuildRuntimeScene();
                        }
                    }
                }
            }
        }
        hovered_light_gizmo_entity_id_ = light_gizmo_drag_.entity_id;
        return true;
    }

    if (!viewport_image_hovered_ || !viewport_image_left_clicked_) {
        return false;
    }

    EditorEntityId light_entity_id =
        PickViewportLightOriginGizmo(viewport_mouse_position_);
    LightGizmoDragMode mode = LightGizmoDragMode::Position;
    if (light_entity_id.empty()) {
        light_entity_id =
            PickViewportLightDirectionGizmo(viewport_mouse_position_);
        mode = LightGizmoDragMode::Direction;
    }
    if (light_entity_id.empty()) {
        return false;
    }

    EditorEntity* entity = document_.FindEntity(light_entity_id);
    if (!entity || !entity->has_light) {
        return false;
    }

    Vec3 world_position = GetEditorWorldPosition(document_, *entity);
    Vec3 direction_origin_world_position = world_position;
    if (mode == LightGizmoDragMode::Position) {
        if (!EditorLightUsesPosition(entity->light.type)) {
            return false;
        }
    } else {
        if (!LightUsesDirection(entity->light.type) ||
            !BuildLightDirectionHandleWorldPosition(
                *entity, &world_position)) {
            return false;
        }
    }
    const EditorRay ray =
        BuildEditorPickingRay(editor_camera_, viewport_mouse_uv_);
    Vec3 plane_position;
    if (!ProjectRayOnEditorPlane(
            ray, world_position, plane_normal, &plane_position)) {
        return true;
    }

    light_gizmo_drag_ = LightGizmoDragState{};
    light_gizmo_drag_.active = true;
    light_gizmo_drag_.mode = mode;
    light_gizmo_drag_.entity_id = entity->id;
    light_gizmo_drag_.start_world_position = world_position;
    light_gizmo_drag_.direction_origin_world_position =
        direction_origin_world_position;
    light_gizmo_drag_.start_hit_offset = world_position - plane_position;
    light_gizmo_drag_.start_mouse_position = viewport_mouse_position_;
    light_gizmo_drag_.before = MakeSnapshot();
    hovered_light_gizmo_entity_id_ = entity->id;
    selected_entity_id_ = entity->id;
    viewport_camera_dragging_ = false;
    return true;
}

void EditorApp::FinishLightGizmoDrag() {
    if (!light_gizmo_drag_.active) {
        return;
    }

    const bool changed =
        light_gizmo_drag_.dragging && light_gizmo_drag_.changed;
    const EditorEntityId entity_id = light_gizmo_drag_.entity_id;
    const LightGizmoDragMode mode = light_gizmo_drag_.mode;
    EditorStateSnapshot before = std::move(light_gizmo_drag_.before);
    light_gizmo_drag_ = LightGizmoDragState{};

    if (!changed) {
        return;
    }
    command_stack_.Push(
        mode == LightGizmoDragMode::Direction ? "Aim Light Gizmo" :
            "Move Light Gizmo",
        std::move(before), MakeSnapshot());
    if (const EditorEntity* entity = document_.FindEntity(entity_id)) {
        AddLog(
            "Info",
            std::string(
                mode == LightGizmoDragMode::Direction ?
                    "Aimed light: " : "Moved light: ") +
                entity->name);
    }
}

bool EditorApp::BuildCameraFrustumScreenOverlay(
    const EditorEntity& entity,
    std::array<EditorCameraFrustumScreenLine,
               kEditorCameraFrustumLineCount>* screen_lines,
    Vec2* origin_screen,
    bool* origin_visible) const {
    if (!screen_lines || !origin_screen || !origin_visible ||
        !entity.visible || !entity.has_camera) {
        return false;
    }

    const Mat4 view_projection = editor_camera_.GetViewProjectionMatrix();
    const float aspect_ratio =
        viewport_render_width_ > 0 && viewport_render_height_ > 0 ?
            static_cast<float>(viewport_render_width_) /
                static_cast<float>(viewport_render_height_) :
            16.0f / 9.0f;

    const Mat4 world = BuildEditorWorldMatrix(document_, entity);
    const Vec3 origin = Vec3(world[3]);
    EditorCameraFrustumDesc frustum;
    frustum.origin = origin;
    frustum.forward = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 0.0f, -1.0f, 0.0f)),
        Vec3(0.0f, 0.0f, -1.0f));
    frustum.right = NormalizeOrDefault(
        Vec3(world * Vec4(1.0f, 0.0f, 0.0f, 0.0f)),
        Vec3(1.0f, 0.0f, 0.0f));
    frustum.up = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 1.0f, 0.0f, 0.0f)),
        Vec3(0.0f, 1.0f, 0.0f));
    frustum.orthographic =
        entity.camera.projection == EditorCameraProjection::Orthographic;
    frustum.vertical_fov = entity.camera.fov;
    frustum.orthographic_size = entity.camera.orthographic_size;
    frustum.aspect_ratio = aspect_ratio;
    frustum.near_plane = entity.camera.near_plane;
    frustum.far_plane = entity.camera.far_plane;
    frustum.visual_far_plane = ComputeEditorCameraFrustumVisualFarPlane(
        entity.camera.near_plane, entity.camera.far_plane,
        ComputeEditorGizmoLength(origin, editor_camera_.GetPosition()) *
            2.25f);

    *origin_visible = ProjectEditorWorldPointToViewport(
        view_projection, origin, viewport_image_min_,
        viewport_image_max_, origin_screen);

    const auto world_lines = BuildEditorCameraFrustumLines(frustum);
    bool any_visible = *origin_visible;
    for (size_t index = 0; index < world_lines.size(); ++index) {
        EditorCameraFrustumScreenLine screen_line;
        if (ProjectEditorWorldPointToViewportUnclipped(
                view_projection, world_lines[index].from,
                viewport_image_min_, viewport_image_max_,
                &screen_line.from) &&
            ProjectEditorWorldPointToViewportUnclipped(
                view_projection, world_lines[index].to,
                viewport_image_min_, viewport_image_max_,
                &screen_line.to)) {
            screen_line.visible = ClipEditorScreenSegmentToViewport(
                viewport_image_min_, viewport_image_max_,
                &screen_line.from, &screen_line.to);
        }
        (*screen_lines)[index] = screen_line;
        any_visible = any_visible || screen_line.visible;
    }

    return any_visible;
}

bool EditorApp::BuildCameraAimHandleWorldPosition(
    const EditorEntity& entity, Vec3* handle_world_position) const {
    if (!handle_world_position || !entity.visible || !entity.has_camera) {
        return false;
    }

    const float aspect_ratio =
        viewport_render_width_ > 0 && viewport_render_height_ > 0 ?
            static_cast<float>(viewport_render_width_) /
                static_cast<float>(viewport_render_height_) :
            16.0f / 9.0f;

    const Mat4 world = BuildEditorWorldMatrix(document_, entity);
    const Vec3 origin = Vec3(world[3]);
    EditorCameraFrustumDesc frustum;
    frustum.origin = origin;
    frustum.forward = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 0.0f, -1.0f, 0.0f)),
        Vec3(0.0f, 0.0f, -1.0f));
    frustum.right = NormalizeOrDefault(
        Vec3(world * Vec4(1.0f, 0.0f, 0.0f, 0.0f)),
        Vec3(1.0f, 0.0f, 0.0f));
    frustum.up = NormalizeOrDefault(
        Vec3(world * Vec4(0.0f, 1.0f, 0.0f, 0.0f)),
        Vec3(0.0f, 1.0f, 0.0f));
    frustum.orthographic =
        entity.camera.projection == EditorCameraProjection::Orthographic;
    frustum.vertical_fov = entity.camera.fov;
    frustum.orthographic_size = entity.camera.orthographic_size;
    frustum.aspect_ratio = aspect_ratio;
    frustum.near_plane = entity.camera.near_plane;
    frustum.far_plane = entity.camera.far_plane;
    frustum.visual_far_plane = ComputeEditorCameraFrustumVisualFarPlane(
        entity.camera.near_plane, entity.camera.far_plane,
        ComputeEditorGizmoLength(origin, editor_camera_.GetPosition()) *
            2.25f);

    *handle_world_position = BuildEditorCameraFrustumAimHandle(frustum);
    return true;
}

bool EditorApp::BuildLightScreenOverlay(
    const EditorEntity& entity,
    std::array<EditorLightOverlayScreenLine,
               kEditorLightOverlayLineCount>* screen_lines,
    Vec2* origin_screen,
    bool* origin_visible) const {
    if (!screen_lines || !origin_screen || !origin_visible ||
        !entity.visible || !entity.has_light) {
        return false;
    }

    const Mat4 view_projection = editor_camera_.GetViewProjectionMatrix();
    const Vec3 origin = GetEditorWorldPosition(document_, entity);

    EditorLightOverlayDesc desc;
    desc.type = entity.light.type;
    desc.origin = origin;
    desc.direction = entity.light.direction;
    desc.range = entity.light.range;
    desc.visual_length =
        ComputeEditorGizmoLength(origin, editor_camera_.GetPosition()) *
        1.8f;

    *origin_visible = ProjectEditorWorldPointToViewport(
        view_projection, origin, viewport_image_min_,
        viewport_image_max_, origin_screen);

    const EditorLightOverlay overlay = BuildEditorLightOverlay(desc);
    bool any_visible = *origin_visible;
    for (size_t index = 0; index < overlay.lines.size(); ++index) {
        EditorLightOverlayScreenLine screen_line;
        const EditorLightOverlayLine& world_line = overlay.lines[index];
        if (world_line.visible &&
            ProjectEditorWorldPointToViewportUnclipped(
                view_projection, world_line.from,
                viewport_image_min_, viewport_image_max_,
                &screen_line.from) &&
            ProjectEditorWorldPointToViewportUnclipped(
                view_projection, world_line.to,
                viewport_image_min_, viewport_image_max_,
                &screen_line.to)) {
            screen_line.visible = ClipEditorScreenSegmentToViewport(
                viewport_image_min_, viewport_image_max_,
                &screen_line.from, &screen_line.to);
        }
        (*screen_lines)[index] = screen_line;
        any_visible = any_visible || screen_line.visible;
    }

    return any_visible;
}

bool EditorApp::BuildLightDirectionHandleWorldPosition(
    const EditorEntity& entity, Vec3* handle_world_position) const {
    if (!handle_world_position || !entity.visible || !entity.has_light ||
        !LightUsesDirection(entity.light.type)) {
        return false;
    }

    const Vec3 origin = GetEditorWorldPosition(document_, entity);
    EditorLightOverlayDesc desc;
    desc.type = entity.light.type;
    desc.origin = origin;
    desc.direction = entity.light.direction;
    desc.range = entity.light.range;
    desc.visual_length =
        ComputeEditorGizmoLength(origin, editor_camera_.GetPosition()) *
        1.8f;

    const EditorLightOverlay overlay = BuildEditorLightOverlay(desc);
    if (!overlay.lines[0].visible) {
        return false;
    }
    *handle_world_position = overlay.lines[0].to;
    return true;
}

void EditorApp::DrawCameraFrustums(ToolUI& ui) const {
    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_camera) {
            continue;
        }

        std::array<EditorCameraFrustumScreenLine,
                   kEditorCameraFrustumLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildCameraFrustumScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        const bool selected = entity.id == selected_entity_id_;
        const bool hovered = entity.id == hovered_camera_gizmo_entity_id_;
        const bool active_drag =
            camera_gizmo_drag_.active &&
            entity.id == camera_gizmo_drag_.entity_id;
        const bool active_scene_camera =
            entity.id == document_.GetActiveCameraId();
        Vec4 color(0.88f, 0.9f, 0.94f, 0.55f);
        if (selected || hovered || active_drag) {
            color = Vec4(0.28f, 0.85f, 1.0f, 0.95f);
        }
        if (active_scene_camera) {
            color = Vec4(1.0f, 0.78f, 0.24f, 0.95f);
        }
        const float thickness =
            selected || hovered || active_drag || active_scene_camera ?
                2.0f : 1.0f;

        for (const EditorCameraFrustumScreenLine& line : screen_lines) {
            if (!line.visible) {
                continue;
            }
            ui.DrawLine(line.from, line.to, color, thickness);
        }

        Vec3 aim_world;
        Vec2 aim_screen;
        if (BuildCameraAimHandleWorldPosition(entity, &aim_world) &&
            ProjectEditorWorldPointToViewport(
                editor_camera_.GetViewProjectionMatrix(), aim_world,
                viewport_image_min_, viewport_image_max_, &aim_screen)) {
            ui.DrawCircleFilled(
                aim_screen,
                selected || hovered || active_drag || active_scene_camera ?
                    4.75f : 3.75f,
                color);
        }

        if (origin_visible) {
            ui.DrawCircleFilled(
                origin_screen,
                selected || hovered || active_drag || active_scene_camera ?
                    5.0f : 4.0f,
                color);
        }
    }
}

void EditorApp::DrawLightOverlays(ToolUI& ui) const {
    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_light) {
            continue;
        }

        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildLightScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        const bool selected = entity.id == selected_entity_id_;
        const bool hovered = entity.id == hovered_light_gizmo_entity_id_;
        const bool active_drag =
            light_gizmo_drag_.active &&
            entity.id == light_gizmo_drag_.entity_id;
        const Vec4 color =
            selected || hovered || active_drag ?
                Vec4(1.0f, 0.92f, 0.18f, 0.95f) :
                LightOverlayColor(entity.light.type, 0.72f);
        const float thickness =
            selected || hovered || active_drag ? 2.25f : 1.25f;

        for (const EditorLightOverlayScreenLine& line : screen_lines) {
            if (!line.visible) {
                continue;
            }
            ui.DrawLine(line.from, line.to, color, thickness);
            if (LightUsesDirection(entity.light.type)) {
                ui.DrawCircleFilled(
                    line.to,
                    selected || hovered || active_drag ? 4.75f : 3.75f,
                    color);
            }
        }

        if (origin_visible) {
            ui.DrawCircleFilled(
                origin_screen,
                selected || hovered || active_drag ? 5.0f : 4.0f,
                color);
        }
    }
}

void EditorApp::DrawTranslateGizmo(ToolUI& ui) const {
    if (!play_session_.IsEditing()) {
        return;
    }

    std::array<EditorTranslateGizmoScreenSegment, 3> segments;
    Vec2 origin_screen;
    if (!BuildSelectedTranslateGizmoScreenSegments(
            &segments, &origin_screen)) {
        return;
    }

    const EditorGizmoAxis emphasized_axis =
        active_gizmo_axis_ != EditorGizmoAxis::None ?
            active_gizmo_axis_ : hovered_gizmo_axis_;
    for (const EditorTranslateGizmoScreenSegment& segment : segments) {
        if (!segment.visible) {
            continue;
        }

        const bool emphasized = segment.axis == emphasized_axis;
        const Vec4 color = emphasized ?
            Vec4(1.0f, 0.92f, 0.18f, 1.0f) :
            GizmoAxisColor(segment.axis);
        const float thickness = emphasized ? 4.0f : 2.5f;
        const float handle_radius = emphasized ? 6.5f : 5.0f;
        ui.DrawLine(segment.from, segment.to,
                    Vec4(0.0f, 0.0f, 0.0f, 0.75f), thickness + 2.0f);
        ui.DrawLine(segment.from, segment.to, color, thickness);
        ui.DrawCircleFilled(segment.to, handle_radius + 1.5f,
                            Vec4(0.0f, 0.0f, 0.0f, 0.75f));
        ui.DrawCircleFilled(segment.to, handle_radius, color);
    }
    ui.DrawCircleFilled(origin_screen, 4.5f,
                        Vec4(0.95f, 0.95f, 0.95f, 1.0f));
}

EditorEntityId EditorApp::PickViewportCameraGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_camera) {
            continue;
        }

        std::array<EditorCameraFrustumScreenLine,
                   kEditorCameraFrustumLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildCameraFrustumScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        EditorCameraFrustumScreenHit hit;
        if (PickEditorCameraFrustumScreen(
                mouse_position, origin_screen, origin_visible,
                screen_lines, 6.0f, 8.0f, &hit) &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportCameraOriginGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_camera) {
            continue;
        }

        std::array<EditorCameraFrustumScreenLine,
                   kEditorCameraFrustumLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildCameraFrustumScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        EditorCameraFrustumScreenHit hit;
        if (PickEditorCameraFrustumScreen(
                mouse_position, origin_screen, origin_visible,
                screen_lines, 6.0f, 8.0f, &hit) &&
            hit.origin &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportCameraAimGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_camera) {
            continue;
        }

        Vec3 aim_world;
        Vec2 aim_screen;
        const bool aim_visible =
            BuildCameraAimHandleWorldPosition(entity, &aim_world) &&
            ProjectEditorWorldPointToViewport(
                editor_camera_.GetViewProjectionMatrix(), aim_world,
                viewport_image_min_, viewport_image_max_, &aim_screen);

        EditorCameraFrustumScreenHit hit;
        if (PickEditorCameraFrustumAimHandleScreen(
                mouse_position, aim_screen, aim_visible, 8.0f, &hit) &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportLightGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_light) {
            continue;
        }

        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildLightScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        EditorLightOverlayScreenHit hit;
        if (PickEditorLightOverlayScreen(
                mouse_position, origin_screen, origin_visible,
                screen_lines, 6.0f, 8.0f, &hit) &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportLightOriginGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_light ||
            !EditorLightUsesPosition(entity.light.type)) {
            continue;
        }

        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildLightScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        EditorLightOverlayScreenHit hit;
        if (PickEditorLightOverlayOriginScreen(
                mouse_position, origin_screen, origin_visible,
                screen_lines, 6.0f, 8.0f, &hit) &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportLightDirectionGizmo(
    const Vec2& mouse_position) const {
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_light ||
            !LightUsesDirection(entity.light.type)) {
            continue;
        }

        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount> screen_lines;
        Vec2 origin_screen;
        bool origin_visible = false;
        if (!BuildLightScreenOverlay(
                entity, &screen_lines, &origin_screen, &origin_visible)) {
            continue;
        }

        EditorLightOverlayScreenHit hit;
        if (PickEditorLightOverlayDirectionHandleScreen(
                mouse_position, screen_lines, 8.0f, &hit) &&
            hit.distance_pixels < best_distance) {
            best_distance = hit.distance_pixels;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

EditorEntityId EditorApp::PickViewportEntity(
    const Vec2& viewport_uv, const Vec2& mouse_position) const {
    if (const EditorEntityId camera_entity =
            PickViewportCameraGizmo(mouse_position);
        !camera_entity.empty()) {
        return camera_entity;
    }
    if (const EditorEntityId light_entity =
            PickViewportLightGizmo(mouse_position);
        !light_entity.empty()) {
        return light_entity;
    }

    const EditorRay ray = BuildEditorPickingRay(editor_camera_, viewport_uv);
    float best_distance = std::numeric_limits<float>::max();
    EditorEntityId best_entity;

    for (const EditorEntity& entity : document_.GetEntities()) {
        if (!entity.visible || !entity.has_mesh) {
            continue;
        }

        EditorLocalBounds local_bounds;
        if (!GetEntityMeshLocalBounds(entity, &local_bounds)) {
            continue;
        }

        const Mat4 world = BuildEditorWorldMatrix(document_, entity);
        float distance = 0.0f;
        if (IntersectEditorRayBounds(ray, world, local_bounds, &distance) &&
            distance < best_distance) {
            best_distance = distance;
            best_entity = entity.id;
        }
    }

    return best_entity;
}

bool EditorApp::EnsureViewportRenderTargets(uint32_t width,
                                            uint32_t height) {
    IRenderer* renderer = engine_.GetRenderer();
    if (!renderer || width == 0 || height == 0) {
        return false;
    }

    if (viewport_color_target_ == INVALID_TEXTURE) {
        RenderTextureDesc color_desc;
        color_desc.width = width;
        color_desc.height = height;
        color_desc.format = RHITextureFormat::R8G8B8A8_UNORM;
        color_desc.filter = RHISamplerFilter::Linear;
        viewport_color_target_ = renderer->CreateRenderTexture(color_desc);

        RenderTextureDesc depth_desc = color_desc;
        depth_desc.format = RHITextureFormat::D32_SFLOAT;
        depth_desc.filter = RHISamplerFilter::Nearest;
        viewport_depth_target_ = renderer->CreateRenderTexture(depth_desc);
        if (viewport_color_target_ == INVALID_TEXTURE ||
            viewport_depth_target_ == INVALID_TEXTURE) {
            CleanupViewportRenderTargets();
            AddLog("Error", "Failed to create viewport render targets");
            return false;
        }
    } else if (viewport_render_width_ != width ||
               viewport_render_height_ != height) {
        if (!renderer->ResizeRenderTexture(
                viewport_color_target_, width, height) ||
            !renderer->ResizeRenderTexture(
                viewport_depth_target_, width, height)) {
            AddLog("Error", "Failed to resize viewport render targets");
            return false;
        }
    }

    viewport_render_width_ = width;
    viewport_render_height_ = height;
    const float aspect_ratio =
        static_cast<float>(std::max(1u, width)) /
        static_cast<float>(std::max(1u, height));
    editor_camera_.SetAspectRatio(aspect_ratio);
    if (viewport_scene_camera_preview_enabled_) {
        SyncEditorCameraToSceneCamera();
    }
    return true;
}

void EditorApp::CleanupViewportRenderTargets() {
    IRenderer* renderer = engine_.GetRenderer();
    if (renderer) {
        if (viewport_depth_target_ != INVALID_TEXTURE) {
            renderer->DestroyTexture(viewport_depth_target_);
        }
        if (viewport_color_target_ != INVALID_TEXTURE) {
            renderer->DestroyTexture(viewport_color_target_);
        }
    }
    viewport_color_target_ = INVALID_TEXTURE;
    viewport_depth_target_ = INVALID_TEXTURE;
    viewport_render_width_ = 0;
    viewport_render_height_ = 0;
}

void EditorApp::AddViewportRenderGraphPass(
    RenderGraph& graph, const RenderFrameData& frame_data) {
    if (viewport_color_target_ == INVALID_TEXTURE ||
        viewport_depth_target_ == INVALID_TEXTURE) {
        return;
    }

    const TextureHandle color_target = viewport_color_target_;
    const TextureHandle depth_target = viewport_depth_target_;
    const Mat4 view_projection = editor_camera_.GetViewProjectionMatrix();
    const Vec3 camera_position = editor_camera_.GetPosition();
    const float time = frame_data.frame.time;
    const Vec4 clear_color = Vec4(0.055f, 0.065f, 0.08f, 1.0f);
    graph.AddPass(
        "Editor Viewport",
        [color_target, depth_target, clear_color, &frame_data](
            RenderGraphPassBuilder& builder) {
            for (const DrawCall& draw : frame_data.draws) {
                for (const auto& [name, texture] :
                     draw.material.GetTextures()) {
                    (void)name;
                    builder.ReadTexture(texture);
                }
            }
            builder.ReadTexture(frame_data.environment.skybox);
            builder.ReadTexture(frame_data.environment.irradiance);
            builder.ReadTexture(frame_data.environment.prefiltered);
            builder.ReadTexture(frame_data.environment.brdf_lut);
            builder.WriteColor(
                color_target,
                RenderGraphAttachmentOps::ClearColorStore(
                    clear_color.r, clear_color.g, clear_color.b,
                    clear_color.a));
            builder.WriteDepth(
                depth_target,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        },
        [color_target, depth_target, view_projection, camera_position, time,
         clear_color](
            const RenderGraphContext& context) {
            SceneRenderPassDesc desc;
            desc.color_target = color_target;
            desc.depth_target = depth_target;
            desc.clear_color = clear_color;
            desc.color_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(color_target),
                RenderGraphTextureAccess::ColorAttachment,
                RenderGraphAttachmentOps::ClearColorStore(
                    clear_color.r, clear_color.g, clear_color.b,
                    clear_color.a));
            desc.depth_attachment_ops = context.GetAttachmentOps(
                RenderGraphResource::Texture(depth_target),
                RenderGraphTextureAccess::DepthAttachment,
                RenderGraphAttachmentOps::ClearDepthStore(1.0f));
            desc.SetViewProjection(view_projection, camera_position, time);
            return context.renderer->RenderScenePass(
                context.command_buffer, context.image_index, desc);
        });
}

bool EditorApp::Undo() {
    if (!EnsureEditMode("undoing scene edits")) {
        return false;
    }
    if (!command_stack_.Undo(&document_, &selected_entity_id_)) {
        return false;
    }
    RebuildRuntimeScene();
    AddLog("Info", "Undo");
    return true;
}

bool EditorApp::Redo() {
    if (!EnsureEditMode("redoing scene edits")) {
        return false;
    }
    if (!command_stack_.Redo(&document_, &selected_entity_id_)) {
        return false;
    }
    RebuildRuntimeScene();
    AddLog("Info", "Redo");
    return true;
}

void EditorApp::CreateEmptyEntity(EditorEntityId parent_id) {
    if (!EnsureEditMode("creating entities")) {
        return;
    }

    const bool create_child = !parent_id.empty();
    ApplyDocumentEdit(
        create_child ? "Create Child Entity" : "Create Empty Entity",
        [this, parent_id = std::move(parent_id), create_child]() mutable {
            EditorEntity& entity =
                document_.CreateEntity(
                    create_child ? "Child Entity" : "Empty Entity",
                    std::move(parent_id));
            selected_entity_id_ = entity.id;
            AddLog("Info",
                   create_child ? "Created child entity" :
                       "Created empty entity");
            return true;
        });
}

void EditorApp::DuplicateSelectedEntity() {
    if (!EnsureEditMode("duplicating entities")) {
        return;
    }
    if (selected_entity_id_.empty()) {
        return;
    }
    const EditorEntityId source_id = selected_entity_id_;
    ApplyDocumentEdit(
        "Duplicate Entity",
        [this, source_id]() {
            EditorEntityId duplicated_id;
            if (!document_.DuplicateEntity(source_id, &duplicated_id)) {
                return false;
            }
            selected_entity_id_ = duplicated_id;
            AddLog("Info", "Duplicated selected entity");
            return true;
        });
}

void EditorApp::DeleteSelectedEntity() {
    if (!EnsureEditMode("deleting entities")) {
        return;
    }
    if (selected_entity_id_.empty()) {
        return;
    }
    const EditorEntityId deleted_id = selected_entity_id_;
    ApplyDocumentEdit(
        "Delete Entity",
        [this, deleted_id]() {
            if (!document_.DeleteEntity(deleted_id)) {
                return false;
            }
            selected_entity_id_.clear();
            AddLog("Info", "Deleted selected entity");
            return true;
        });
}

void EditorApp::HandleEditorShortcuts() {
    InputSystem* input = engine_.GetInputSystem();
    ToolUI* tool_ui = engine_.GetToolUI();
    if (!input || (tool_ui && tool_ui->WantsKeyboardCapture())) {
        return;
    }

    const IKeyboardDevice* keyboard = input->GetKeyboard();
    if (!keyboard) {
        return;
    }

    const bool shortcut_modifier =
        keyboard->IsKeyDown(KeyCode::LeftControl) ||
        keyboard->IsKeyDown(KeyCode::RightControl) ||
        keyboard->IsKeyDown(KeyCode::LeftSuper) ||
        keyboard->IsKeyDown(KeyCode::RightSuper);
    const bool shift_down =
        keyboard->IsKeyDown(KeyCode::LeftShift) ||
        keyboard->IsKeyDown(KeyCode::RightShift);
    auto shortcut_pressed = [keyboard, shortcut_modifier](KeyCode key) {
        return shortcut_modifier && keyboard->WasKeyPressedThisFrame(key);
    };

    if (!play_session_.IsEditing()) {
        if (!shortcut_modifier &&
            keyboard->WasKeyPressedThisFrame(KeyCode::F)) {
            FrameSelectedEntity();
        }
        return;
    }

    if (shortcut_pressed(KeyCode::S)) {
        SaveScene();
    }
    if (shortcut_pressed(KeyCode::N)) {
        RequestProjectAction(ProjectAction::NewScene);
    }
    if (shortcut_pressed(KeyCode::O)) {
        RequestProjectAction(ProjectAction::LoadScene, {},
                             current_scene_path_);
    }
    if (shortcut_pressed(KeyCode::Z)) {
        if (shift_down) {
            Redo();
        } else {
            Undo();
        }
    }
    if (shortcut_pressed(KeyCode::Y)) {
        Redo();
    }
    if (shortcut_pressed(KeyCode::D)) {
        DuplicateSelectedEntity();
    }
    if (keyboard->WasKeyPressedThisFrame(KeyCode::Delete)) {
        DeleteSelectedEntity();
    }
    if (!shortcut_modifier && keyboard->WasKeyPressedThisFrame(KeyCode::F)) {
        FrameSelectedEntity();
    }
}

EditorStateSnapshot EditorApp::MakeSnapshot() const {
    return EditorStateSnapshot{
        .document = document_,
        .selected_entity_id = selected_entity_id_,
    };
}

void EditorApp::DrawToolUI(ToolUI& ui) {
    viewport_image_hovered_ = false;
    viewport_image_active_ = false;
    viewport_image_left_clicked_ = false;
    viewport_window_focused_ = false;
    HandleEditorShortcuts();
    DrawMainMenu(ui);
    if (show_hierarchy_) {
        DrawHierarchyPanel(ui);
    }
    if (show_inspector_) {
        DrawInspectorPanel(ui);
    }
    if (show_viewport_) {
        DrawViewportPanel(ui);
    }
    if (show_project_panel_) {
        DrawProjectPanel(ui);
    }
    if (show_asset_browser_) {
        DrawAssetBrowserPanel(ui);
    }
    if (show_console_) {
        DrawConsolePanel(ui);
    }
    if (show_performance_) {
        DrawPerformancePanel(ui);
    }
    DrawPendingProjectActionModal(ui);
}

void EditorApp::DrawMainMenu(ToolUI& ui) {
    if (!ui.BeginMainMenuBar()) {
        return;
    }

    const bool can_edit = play_session_.IsEditing();

    if (ui.BeginMenu("File")) {
        if (ui.MenuItem("New Project", {}, false, can_edit)) {
            RequestProjectAction(
                ProjectAction::NewProject,
                NormalizeUserPath(project_root_input_));
        }
        if (ui.MenuItem("Open Project", {}, false, can_edit)) {
            RequestProjectAction(
                ProjectAction::OpenProject,
                NormalizeUserPath(project_root_input_));
        }
        DrawOpenRecentProjectsMenu(ui, can_edit);
        ui.Separator();
        if (ui.MenuItem("New Scene", "Ctrl+N", false, can_edit)) {
            RequestProjectAction(ProjectAction::NewScene);
        }
        if (ui.MenuItem("Load Scene", "Ctrl+O", false, can_edit)) {
            RequestProjectAction(
                ProjectAction::LoadScene,
                {}, current_scene_path_);
        }
        {
            std::filesystem::path scene_path{scene_path_input_};
            if (scene_path.is_relative()) {
                scene_path = project_root_ / scene_path;
            }
            scene_path = scene_path.lexically_normal();
            if (ui.MenuItem("Load Scene Path", {}, false, can_edit)) {
                RequestProjectAction(
                    ProjectAction::LoadScene, {}, scene_path);
            }
            if (ui.MenuItem("Save Scene As", {}, false, can_edit)) {
                SaveSceneAs(scene_path);
            }
        }
        if (ui.MenuItem("Save Scene", "Ctrl+S", false, can_edit)) {
            SaveScene();
        }
        ui.Separator();
        if (ui.MenuItem("Project Panel")) {
            show_project_panel_ = true;
        }
        ui.Separator();
        if (ui.MenuItem("Exit")) {
            RequestProjectAction(ProjectAction::Exit);
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Edit")) {
        const bool can_undo = can_edit && command_stack_.CanUndo();
        const bool can_redo = can_edit && command_stack_.CanRedo();
        if (ui.MenuItem("Undo", "Ctrl+Z", false, can_undo)) {
            Undo();
        }
        if (ui.MenuItem("Redo", "Ctrl+Y", false, can_redo)) {
            Redo();
        }
        ui.Separator();
        if (ui.MenuItem("Duplicate Selection", "Ctrl+D",
                        false, can_edit && !selected_entity_id_.empty())) {
            DuplicateSelectedEntity();
        }
        if (ui.MenuItem("Delete Selection", "Delete",
                        false, can_edit && !selected_entity_id_.empty())) {
            DeleteSelectedEntity();
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Create", can_edit)) {
        auto create_procedural_mesh =
            [this](std::string command_name, std::string entity_name,
                   std::string mesh_name, Vec4 base_color) {
                ApplyDocumentEdit(
                    std::move(command_name),
                    [this, entity_name = std::move(entity_name),
                     mesh_name = std::move(mesh_name), base_color]() {
                        EditorEntity& entity =
                            document_.CreateEntity(entity_name);
                        const EditorEntityId id = entity.id;
                        EditorMeshComponentData mesh;
                        mesh.kind = "procedural";
                        mesh.name = mesh_name;
                        mesh.base_color = base_color;
                        if (!document_.AddMeshComponent(
                                id, std::move(mesh))) {
                            return false;
                        }
                        selected_entity_id_ = id;
                        return true;
                    });
            };
        auto create_light =
            [this](std::string entity_name, EditorLightType type) {
                ApplyDocumentEdit(
                    "Create " + entity_name,
                    [this, entity_name = std::move(entity_name), type]() {
                        EditorEntity& entity =
                            document_.CreateEntity(entity_name);
                        const EditorEntityId id = entity.id;
                        EditorLightComponentData light =
                            MakeDefaultLight(type);
                        if (EditorLightUsesPosition(type)) {
                            EditorTransformData transform =
                                entity.transform;
                            transform.position = light.position;
                            if (!document_.SetEntityTransform(
                                    id, transform)) {
                                return false;
                            }
                        }
                        if (!document_.AddLightComponent(
                                id, std::move(light))) {
                            return false;
                        }
                        selected_entity_id_ = id;
                        return true;
                    });
            };

        if (ui.MenuItem("Empty Entity")) {
            CreateEmptyEntity();
        }
        if (ui.MenuItem("Cube")) {
            create_procedural_mesh(
                "Create Cube", "Cube", "cube",
                Vec4(0.35f, 0.62f, 0.95f, 1.0f));
        }
        if (ui.MenuItem("Sphere")) {
            create_procedural_mesh(
                "Create Sphere", "Sphere", "sphere",
                Vec4(0.95f, 0.58f, 0.28f, 1.0f));
        }
        if (ui.MenuItem("Plane")) {
            create_procedural_mesh(
                "Create Plane", "Plane", "quad",
                Vec4(0.46f, 0.72f, 0.50f, 1.0f));
        }
        if (ui.MenuItem("Ambient Light")) {
            create_light("Ambient Light", EditorLightType::Ambient);
        }
        if (ui.MenuItem("Directional Light")) {
            create_light(
                "Directional Light", EditorLightType::Directional);
        }
        if (ui.MenuItem("Point Light")) {
            create_light("Point Light", EditorLightType::Point);
        }
        if (ui.MenuItem("Spot Light")) {
            create_light("Spot Light", EditorLightType::Spot);
        }
        if (ui.MenuItem("Area Light")) {
            create_light("Area Light", EditorLightType::Area);
        }
        if (ui.MenuItem("Camera")) {
            ApplyDocumentEdit(
                "Create Camera",
                [this]() {
                    EditorEntity& entity = document_.CreateEntity("Camera");
                    const EditorEntityId id = entity.id;
                    EditorTransformData transform = entity.transform;
                    transform.position = Vec3(0.0f, 2.2f, 6.0f);
                    if (!document_.SetEntityTransform(id, transform)) {
                        return false;
                    }
                    if (!document_.AddCameraComponent(id)) {
                        return false;
                    }
                    selected_entity_id_ = id;
                    return true;
                });
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Assets")) {
        if (ui.MenuItem("Refresh Assets")) {
            TryRefreshAssets("refreshing assets");
        }
        if (ui.MenuItem("Asset Browser", {}, show_asset_browser_)) {
            show_asset_browser_ = !show_asset_browser_;
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Run")) {
        if (ui.MenuItem("Play", {}, false, can_edit)) {
            StartPlayMode();
        }
        if (ui.MenuItem("Pause", {}, false, play_session_.IsPlaying())) {
            PausePlayMode();
        }
        if (ui.MenuItem("Resume", {}, false, play_session_.IsPaused())) {
            ResumePlayMode();
        }
        if (ui.MenuItem("Step Physics", {}, false,
                        play_session_.IsPaused())) {
            StepPausedPlayMode();
        }
        if (ui.MenuItem("Stop", {}, false, play_session_.IsInPlayMode())) {
            StopPlayMode();
        }
        ui.TextFormat(
            "Mode: %s",
            std::string(EditorModeLabel(play_session_.GetMode())).c_str());
        ui.EndMenu();
    }

    if (ui.BeginMenu("View")) {
        if (ui.MenuItem("Hierarchy", {}, show_hierarchy_)) {
            show_hierarchy_ = !show_hierarchy_;
        }
        if (ui.MenuItem("Inspector", {}, show_inspector_)) {
            show_inspector_ = !show_inspector_;
        }
        if (ui.MenuItem("Viewport", {}, show_viewport_)) {
            show_viewport_ = !show_viewport_;
        }
        if (ui.MenuItem("Frame Selection", "F", false,
                        !selected_entity_id_.empty())) {
            FrameSelectedEntity();
        }
        if (ui.MenuItem("Project", {}, show_project_panel_)) {
            show_project_panel_ = !show_project_panel_;
        }
        if (ui.MenuItem("Asset Browser", {}, show_asset_browser_)) {
            show_asset_browser_ = !show_asset_browser_;
        }
        if (ui.MenuItem("Console", {}, show_console_)) {
            show_console_ = !show_console_;
        }
        if (ui.MenuItem("Performance", {}, show_performance_)) {
            show_performance_ = !show_performance_;
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Help")) {
        ui.Text("Leisure Editor");
        ui.Separator();
        const EditorStatusSummary status = BuildEditorStatusSummary({
            .project_name = project_name_,
            .project_root = project_root_,
            .scene_path = current_scene_path_,
            .mode = play_session_.GetMode(),
            .document = &document_,
            .material_draft_dirty = HasDirtyMaterialAssetPreview(),
            .material_draft_path =
                HasDirtyMaterialAssetPreview() ?
                    asset_preview_.relative_path : std::string{},
        });
        for (const std::string& line : BuildEditorStatusLines(status)) {
            ui.Text(line.c_str());
        }
        ui.EndMenu();
    }

    ui.EndMainMenuBar();
}

void EditorApp::DrawOpenRecentProjectsMenu(ToolUI& ui, bool can_edit) {
    if (!ui.BeginMenu("Open Recent", can_edit)) {
        return;
    }

    if (recent_projects_.empty()) {
        ui.Text("No recent projects");
    } else {
        for (size_t index = 0; index < recent_projects_.size(); ++index) {
            if (ui.MenuItem(recent_projects_[index].c_str(), {}, false,
                            can_edit)) {
                RequestProjectAction(
                    ProjectAction::OpenProject,
                    NormalizeUserPath(recent_projects_[index]));
            }
        }
        ui.Separator();
        if (ui.MenuItem("Clear Recent Projects", {}, false, can_edit)) {
            ClearRecentProjects();
        }
    }
    ui.EndMenu();
}

void EditorApp::DrawHierarchyPanel(ToolUI& ui) {
    ui.SetNextWindowPosition(12.0f, 34.0f);
    ui.SetNextWindowSize(280.0f, 430.0f);
    if (ui.BeginWindow("Hierarchy")) {
        ui.TextFormat("Scene: %s", document_.GetName().c_str());
        ui.TextFormat(
            "Mode: %s",
            std::string(EditorModeLabel(play_session_.GetMode())).c_str());
        ui.Text(document_.IsDirty() ? "Unsaved changes" : "Saved");
        ui.Separator();
        if (ui.Selectable("Scene Root", selected_entity_id_.empty())) {
            selected_entity_id_.clear();
        }
        if (ui.BeginPopupContextItem("hierarchy_root_context")) {
            selected_entity_id_.clear();
            DrawHierarchyContextMenu(ui, nullptr);
            ui.EndPopup();
        }
        AcceptHierarchyEntityDrop(ui, {});
        for (const EditorEntity* entity : document_.GetRootEntities()) {
            if (entity) {
                DrawHierarchyEntity(ui, *entity);
            }
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawHierarchyEntity(ToolUI& ui, const EditorEntity& entity) {
    const bool selected = selected_entity_id_ == entity.id;
    std::string display_name =
        entity.name.empty() ? "Unnamed" : entity.name;
    if (entity.id == document_.GetActiveCameraId() && entity.has_camera) {
        display_name += " [Scene Camera]";
    }
    const std::string label =
        display_name + "##hierarchy_entity_" + entity.id;
    if (ui.Selectable(label, selected)) {
        selected_entity_id_ = entity.id;
    }
    if (ui.BeginPopupContextItem()) {
        selected_entity_id_ = entity.id;
        DrawHierarchyContextMenu(ui, &entity);
        ui.EndPopup();
    }
    if (play_session_.IsEditing() &&
        ui.BeginDragDropSource(kEditorEntityPayloadType, entity.id)) {
        ui.TextFormat("Move %s", display_name.c_str());
        ui.EndDragDropSource();
    }
    AcceptHierarchyEntityDrop(ui, entity.id);

    for (const EditorEntity* child : document_.GetChildren(entity.id)) {
        if (child) {
            DrawHierarchyEntity(ui, *child);
        }
    }
}

void EditorApp::DrawHierarchyContextMenu(
    ToolUI& ui, const EditorEntity* entity) {
    const bool can_edit = play_session_.IsEditing();
    if (entity) {
        const std::string display_name =
            entity->name.empty() ? "Unnamed" : entity->name;
        ui.Text(display_name);
    } else {
        ui.Text("Scene Root");
    }
    ui.Separator();

    if (ui.MenuItem(entity ? "Create Child Entity" : "Create Empty Entity",
                    {}, false, can_edit)) {
        CreateEmptyEntity(entity ? entity->id : EditorEntityId{});
    }

    if (!entity) {
        return;
    }

    if (ui.MenuItem("Frame Selection", "F")) {
        FrameSelectedEntity();
    }
    ui.Separator();
    if (ui.MenuItem("Duplicate", "Ctrl+D", false, can_edit)) {
        DuplicateSelectedEntity();
    }
    if (ui.MenuItem("Delete", "Delete", false, can_edit)) {
        DeleteSelectedEntity();
    }
}

void EditorApp::AcceptHierarchyEntityDrop(
    ToolUI& ui, EditorEntityId new_parent_id) {
    if (!play_session_.IsEditing()) {
        return;
    }

    if (!ui.BeginDragDropTarget()) {
        return;
    }

    std::string dropped_id;
    if (ui.AcceptDragDropPayload(kEditorEntityPayloadType, &dropped_id)) {
        const EditorEntityId dropped_entity_id = dropped_id;
        ApplyDocumentEditWithRuntimeSync(
            "Reparent Entity",
            [this, dropped_id, new_parent_id = std::move(new_parent_id)]() {
                if (!document_.SetEntityParent(dropped_id, new_parent_id)) {
                    return false;
                }
                selected_entity_id_ = dropped_id;
                if (new_parent_id.empty()) {
                    AddLog("Info", "Moved entity to Scene Root");
                } else if (const EditorEntity* parent =
                               document_.FindEntity(new_parent_id)) {
                    AddLog("Info", "Moved entity under: " + parent->name);
                }
                return true;
            },
            [this, dropped_entity_id]() {
                return SyncRuntimeEntityParent(dropped_entity_id);
            });
    }
    ui.EndDragDropTarget();
}

void EditorApp::DrawEntityMetadataEditor(
    ToolUI& ui, const EditorEntity& entity) {
    const EditorEntityId id = entity.id;

    std::string editor_note;
    if (const auto note_it =
            entity.editor_metadata.find(kEditorNoteMetadataKey);
        note_it != entity.editor_metadata.end()) {
        editor_note = note_it->second;
    }
    if (ui.InputText("Editor Note", &editor_note)) {
        ApplyEditorDocumentEdit(
            "Set Editor Note",
            EditorMetadataMergeKey(id, kEditorNoteMetadataKey),
            [this, id, editor_note]() {
                if (editor_note.empty()) {
                    return document_.ClearEntityEditorMetadata(
                        id, kEditorNoteMetadataKey);
                }
                return document_.SetEntityEditorMetadata(
                    id, kEditorNoteMetadataKey, editor_note);
            });
    }

    std::vector<std::pair<std::string, std::string>> custom_metadata;
    custom_metadata.reserve(entity.editor_metadata.size());
    for (const auto& [key, value] : entity.editor_metadata) {
        if (key == kEditorNoteMetadataKey) {
            continue;
        }
        custom_metadata.emplace_back(key, value);
    }

    ui.Separator();
    if (custom_metadata.empty()) {
        ui.Text("Custom Metadata: none");
    } else {
        ui.Text("Custom Metadata");
    }
    for (const auto& [key, current_value] : custom_metadata) {
        ui.TextFormat("Key: %s", key.c_str());

        std::string value = current_value;
        const std::string value_label =
            "Value##metadata_value:" + key;
        if (ui.InputText(value_label, &value)) {
            ApplyEditorDocumentEdit(
                "Set Metadata",
                EditorMetadataMergeKey(id, key),
                [this, id, key, value]() {
                    return document_.SetEntityEditorMetadata(
                        id, key, value);
                });
        }

        const std::string remove_label =
            "Remove##metadata_remove:" + key;
        if (ui.Button(remove_label)) {
            ApplyEditorDocumentEdit(
                "Remove Metadata",
                [this, id, key]() {
                    return document_.ClearEntityEditorMetadata(
                        id, key);
                });
        }
    }

    ui.Separator();
    ui.InputText("New Key", &metadata_new_key_);
    ui.InputText("New Value", &metadata_new_value_);
    const bool can_add_metadata = HasNonWhitespace(metadata_new_key_);
    ui.BeginDisabled(!can_add_metadata);
    if (ui.Button("Add Metadata") && can_add_metadata) {
        const EditorEntityId entity_id = id;
        const std::string key = metadata_new_key_;
        const std::string value = metadata_new_value_;
        bool metadata_changed = false;
        ApplyEditorDocumentEdit(
            "Add Metadata",
            EditorMetadataMergeKey(entity_id, key),
            [this, entity_id, key, value, &metadata_changed]() {
                metadata_changed = document_.SetEntityEditorMetadata(
                    entity_id, key, value);
                return metadata_changed;
            });
        if (metadata_changed) {
            metadata_new_key_.clear();
            metadata_new_value_.clear();
        }
    }
    if (!can_add_metadata) {
        ui.SetItemTooltip("Metadata key is required");
    }
    ui.EndDisabled();
}

void EditorApp::DrawInspectorPanel(ToolUI& ui) {
    const float display_width = std::max(1.0f, ui.GetDisplayWidth());
    ui.SetNextWindowPosition(std::max(304.0f, display_width - 332.0f), 34.0f);
    ui.SetNextWindowSize(320.0f, 430.0f);
    if (ui.BeginWindow("Inspector")) {
        EditorEntity* selected_entity =
            document_.FindEntity(selected_entity_id_);
        if (!selected_entity) {
            ui.Text("No selection");
            ui.EndWindow();
            return;
        }

        ui.TextFormat("Id: %s", selected_entity->id.c_str());
        ui.TextFormat(
            "Mode: %s",
            std::string(EditorModeLabel(play_session_.GetMode())).c_str());
        if (!play_session_.IsEditing()) {
            ui.TextFormat("Name: %s", selected_entity->name.c_str());
            ui.Text("Play Mode is read-only for editor document data");
            ui.Separator();
            ui.TextFormat("Visible: %s",
                          selected_entity->visible ? "yes" : "no");
            ui.TextFormat(
                "Components: %s%s%s%s",
                selected_entity->has_mesh ? "Mesh " : "",
                selected_entity->has_physics_body ? "Physics " : "",
                selected_entity->has_camera ? "Camera " : "",
                selected_entity->has_light ? "Light " : "");
            ui.Separator();
            ui.Text("Document Transform");
            ui.TextFormat(
                "Position: %.3f %.3f %.3f",
                selected_entity->transform.position.x,
                selected_entity->transform.position.y,
                selected_entity->transform.position.z);
            ui.TextFormat(
                "Rotation: %.3f %.3f %.3f",
                selected_entity->transform.rotation.x,
                selected_entity->transform.rotation.y,
                selected_entity->transform.rotation.z);
            ui.TextFormat(
                "Scale: %.3f %.3f %.3f",
                selected_entity->transform.scale.x,
                selected_entity->transform.scale.y,
                selected_entity->transform.scale.z);

            ui.Separator();
            SceneNode* runtime_node =
                runtime_bridge_.ResolveNode(selected_entity->id);
            EditorRuntimeTransformSnapshot runtime_transform;
            if (CaptureEditorRuntimeTransform(runtime_node,
                                              &runtime_transform)) {
                ui.Text("Runtime Transform");
                ui.TextFormat(
                    "Local Pos: %.3f %.3f %.3f",
                    runtime_transform.local_position.x,
                    runtime_transform.local_position.y,
                    runtime_transform.local_position.z);
                ui.TextFormat(
                    "World Pos: %.3f %.3f %.3f",
                    runtime_transform.world_position.x,
                    runtime_transform.world_position.y,
                    runtime_transform.world_position.z);
                ui.TextFormat(
                    "World Rot: %.3f %.3f %.3f",
                    runtime_transform.world_rotation.x,
                    runtime_transform.world_rotation.y,
                    runtime_transform.world_rotation.z);
                ui.TextFormat(
                    "World Scale: %.3f %.3f %.3f",
                    runtime_transform.world_scale.x,
                    runtime_transform.world_scale.y,
                    runtime_transform.world_scale.z);
            } else {
                ui.Text("Runtime Transform: unavailable");
            }

            ui.Separator();
            EditorRuntimeComponentSnapshot runtime_components;
            if (CaptureEditorRuntimeComponents(
                    runtime_node, &runtime_components)) {
                ui.Text("Runtime Components");
                if (runtime_components.mesh.present) {
                    const EditorRuntimeMeshRendererSnapshot& mesh =
                        runtime_components.mesh;
                    ui.TextFormat("MeshRenderers: %u",
                                  mesh.renderer_count);
                    ui.TextFormat(
                        "Submeshes: %u visible / %u renderable",
                        mesh.visible_submesh_count,
                        mesh.renderable_submesh_count);
                    ui.TextFormat(
                        "Materials: %u (%u values, %u textures)",
                        mesh.material_count, mesh.material_value_count,
                        mesh.material_texture_count);
                    ui.TextFormat("Instances: %u", mesh.instance_count);
                } else {
                    ui.Text("MeshRenderer: none");
                }

                if (runtime_components.camera.present) {
                    const EditorRuntimeCameraSnapshot& camera =
                        runtime_components.camera;
                    const std::string projection_label(
                        RuntimeCameraProjectionLabel(camera.projection));
                    ui.TextFormat("Camera: %s",
                                  projection_label.c_str());
                    if (camera.projection ==
                        EditorRuntimeCameraProjection::Perspective) {
                        ui.TextFormat("FOV: %.1f deg",
                                      glm::degrees(camera.fov));
                    } else {
                        ui.TextFormat("Ortho Size: %.3f",
                                      camera.ortho_size);
                    }
                    ui.TextFormat(
                        "Clip: %.3f / %.3f",
                        camera.near_plane, camera.far_plane);
                    ui.TextFormat(
                        "Aspect: %.3f%s",
                        camera.aspect_ratio,
                        camera.auto_aspect_ratio ? " auto" : "");
                    ui.TextFormat("Layer Mask: 0x%08X",
                                  camera.layer_mask);
                } else {
                    ui.Text("CameraComponent: none");
                }

                if (runtime_components.light.present) {
                    const EditorRuntimeLightSnapshot& light =
                        runtime_components.light;
                    const std::string light_label(
                        RuntimeLightTypeLabel(light.type));
                    ui.TextFormat("Light: %s", light_label.c_str());
                    ui.TextFormat(
                        "Color: %.3f %.3f %.3f",
                        light.color.x, light.color.y, light.color.z);
                    ui.TextFormat("Intensity: %.3f",
                                  light.intensity);
                    if (light.type == EditorRuntimeLightType::Point ||
                        light.type == EditorRuntimeLightType::Spot ||
                        light.type == EditorRuntimeLightType::Area) {
                        ui.TextFormat(
                            "Position: %.3f %.3f %.3f",
                            light.position.x, light.position.y,
                            light.position.z);
                        ui.TextFormat("Range: %.3f", light.range);
                    }
                    if (light.type == EditorRuntimeLightType::Directional ||
                        light.type == EditorRuntimeLightType::Spot ||
                        light.type == EditorRuntimeLightType::Area) {
                        ui.TextFormat(
                            "Direction: %.3f %.3f %.3f",
                            light.direction.x, light.direction.y,
                            light.direction.z);
                    }
                    ui.TextFormat(
                        "Node Transform: %s",
                        light.uses_node_transform ? "yes" : "no");
                    if (light.type == EditorRuntimeLightType::Point ||
                        light.type == EditorRuntimeLightType::Spot ||
                        light.type == EditorRuntimeLightType::Area) {
                        ui.TextFormat(
                            "Casts Shadow: %s",
                            light.casts_shadow ? "yes" : "no");
                    }
                } else {
                    ui.Text("LightComponent: none");
                }

                if (selected_entity->has_physics_body) {
                    EditorRuntimePhysicsBodySnapshot physics_body;
                    if (CaptureEditorRuntimePhysicsBody(
                            engine_.GetPhysicsWorld(),
                            runtime_bridge_.ResolvePhysicsBody(
                                selected_entity->id),
                            &physics_body)) {
                        ui.TextFormat("Physics Body: %u",
                                      physics_body.handle);
                        ui.TextFormat(
                            "Valid: %s",
                            physics_body.valid ? "yes" : "no");
                        if (physics_body.valid) {
                            ui.TextFormat(
                                "Body Pos: %.3f %.3f %.3f",
                                physics_body.position.x,
                                physics_body.position.y,
                                physics_body.position.z);
                            ui.TextFormat(
                                "Body Rot: %.3f %.3f %.3f",
                                physics_body.rotation.x,
                                physics_body.rotation.y,
                                physics_body.rotation.z);
                            ui.TextFormat(
                                "Linear Vel: %.3f %.3f %.3f",
                                physics_body.linear_velocity.x,
                                physics_body.linear_velocity.y,
                                physics_body.linear_velocity.z);
                        }
                    } else {
                        ui.Text("Physics Body: unavailable");
                    }
                } else {
                    ui.Text("PhysicsBody: none");
                }
            } else {
                ui.Text("Runtime Components: unavailable");
            }
            ui.EndWindow();
            return;
        }

        if (ui.CollapsingHeader("Entity", true)) {
            std::string name = selected_entity->name;
            if (ui.InputText("Name", &name)) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Rename Entity",
                    [this, id, name]() {
                        return document_.SetEntityName(id, name);
                    },
                    id);
            }

            bool visible = selected_entity->visible;
            if (ui.Checkbox("Visible", &visible)) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Set Entity Visibility",
                    [this, id, visible]() {
                        return document_.SetEntityVisible(id, visible);
                    },
                    id);
            }

            int layer_mask = static_cast<int>(
                std::min<uint32_t>(selected_entity->layer_mask,
                                   static_cast<uint32_t>(
                                       std::numeric_limits<int>::max())));
            if (ui.InputInt("Layer Mask", &layer_mask)) {
                layer_mask = std::max(0, layer_mask);
                const EditorEntityId id = selected_entity->id;
                const uint32_t new_layer_mask =
                    static_cast<uint32_t>(layer_mask);
                ApplyDocumentEditWithRuntimeSync(
                    "Set Entity Layer Mask",
                    [this, id, new_layer_mask]() {
                        return document_.SetEntityLayerMask(
                            id, new_layer_mask);
                    },
                    [this, id]() {
                        return SyncRuntimeEntityBasics(id);
                    });
            }

            std::string parent_id = selected_entity->parent_id;
            if (ui.InputText("Parent Id", &parent_id)) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEditWithRuntimeSync(
                    "Reparent Entity",
                    [this, id, parent_id]() {
                        return document_.SetEntityParent(id, parent_id);
                    },
                    [this, id]() {
                        return SyncRuntimeEntityParent(id);
                    });
            }
        }

        ui.Separator();
        if (ui.CollapsingHeader("Metadata", false)) {
            DrawEntityMetadataEditor(ui, *selected_entity);
        }

        ui.Separator();
        if (ui.CollapsingHeader("Transform", true)) {
            EditorTransformData transform = selected_entity->transform;
            Vec3 position = transform.position;
            Vec3 rotation = transform.rotation;
            Vec3 scale = transform.scale;
            if (ui.DragFloat3("Position", &position, 0.1f)) {
                transform.position = position;
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEditWithRuntimeSync(
                    "Set Position",
                    "transform:" + id + ":position",
                    [this, id, transform]() {
                        return document_.SetEntityTransform(id, transform);
                    },
                    [this, id]() {
                        return SyncRuntimeEntityBasics(id);
                    });
            }
            if (ui.DragFloat3("Rotation", &rotation, 0.01f)) {
                transform.rotation = rotation;
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEditWithRuntimeSync(
                    "Set Rotation",
                    "transform:" + id + ":rotation",
                    [this, id, transform]() {
                        return document_.SetEntityTransform(id, transform);
                    },
                    [this, id]() {
                        return SyncRuntimeEntityBasics(id);
                    });
            }
            if (ui.DragFloat3("Scale", &scale, 0.05f)) {
                transform.scale = scale;
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEditWithRuntimeSync(
                    "Set Scale",
                    "transform:" + id + ":scale",
                    [this, id, transform]() {
                        return document_.SetEntityTransform(id, transform);
                    },
                    [this, id]() {
                        return SyncRuntimeEntityBasics(id);
                    });
            }
        }

        ui.Separator();
        if (selected_entity->has_mesh &&
            ui.CollapsingHeader("MeshRenderer", true)) {
            const EditorEntityId id = selected_entity->id;
            auto apply_mesh_edit =
                [this, id](std::string name, auto edit) {
                    ApplyDocumentEdit(
                        std::move(name),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_mesh) {
                                return false;
                            }
                            EditorMeshComponentData mesh = entity->mesh;
                            if (!edit(mesh)) {
                                return false;
                            }
                            return document_.SetMeshComponent(
                                id, std::move(mesh));
                        });
                };
            auto apply_mesh_edit_with_sync =
                [this, id](
                    std::string name, std::string merge_key, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        std::move(merge_key),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_mesh) {
                                return false;
                            }
                            EditorMeshComponentData mesh = entity->mesh;
                            if (!edit(mesh)) {
                                return false;
                            }
                            return document_.SetMeshComponent(
                                id, std::move(mesh));
                        },
                        [this, id]() {
                            return SyncRuntimeEntityMeshMaterial(id);
                        });
                };

            ui.TextFormat("Kind: %s", selected_entity->mesh.kind.c_str());
            if (selected_entity->mesh.material_asset_path.empty()) {
                ui.Text("Material Asset: none");
            } else {
                const std::string material_asset_path =
                    selected_entity->mesh.material_asset_path;
                ui.TextFormat(
                    "Material Asset: %s",
                    material_asset_path.c_str());
                if (ui.Button("Select Material Asset")) {
                    SelectAssetInBrowser(material_asset_path);
                }
                if (ui.Button("Reload Material Asset")) {
                    ReloadMaterialAssetReference(id);
                }
                if (ui.Button("Clear Material Asset Reference")) {
                    apply_mesh_edit(
                        "Clear Material Asset Reference",
                        [](EditorMeshComponentData& mesh) {
                            mesh.material_asset_path.clear();
                            return true;
                        });
                }
            }
            if (ui.Button("Save Material Asset")) {
                SaveSelectedMeshMaterialAsAsset(id);
            }
            if (selected_entity->mesh.kind == "gltf") {
                ui.TextFormat("Asset: %s",
                              selected_entity->mesh.path.c_str());
                bool override_material =
                    selected_entity->mesh.override_material;
                if (ui.Checkbox("Override Material", &override_material)) {
                    apply_mesh_edit(
                        "Set glTF Material Override",
                        [override_material](
                            EditorMeshComponentData& mesh) {
                            if (mesh.kind != "gltf") {
                                return false;
                            }
                            mesh.override_material = override_material;
                            mesh.material_asset_path.clear();
                            return true;
                        });
                }
                if (selected_entity->mesh.override_material) {
                    Vec4 color = selected_entity->mesh.base_color;
                    if (ui.ColorEdit4("Base Color", &color)) {
                        apply_mesh_edit_with_sync(
                            "Set glTF Base Color",
                            "mesh:" + id + ":gltf_base_color",
                            [color](EditorMeshComponentData& mesh) {
                                if (mesh.kind != "gltf") {
                                    return false;
                                }
                                mesh.base_color = color;
                                mesh.material_asset_path.clear();
                                return true;
                            });
                    }
                    float roughness = selected_entity->mesh.roughness;
                    if (ui.DragFloat(
                            "Roughness", &roughness, 0.01f, 0.04f, 1.0f)) {
                        roughness = std::clamp(roughness, 0.04f, 1.0f);
                        apply_mesh_edit_with_sync(
                            "Set glTF Roughness",
                            "mesh:" + id + ":gltf_roughness",
                            [roughness](EditorMeshComponentData& mesh) {
                                if (mesh.kind != "gltf") {
                                    return false;
                                }
                                mesh.roughness = roughness;
                                mesh.material_asset_path.clear();
                                return true;
                            });
                    }
                    float metallic = selected_entity->mesh.metallic;
                    if (ui.DragFloat(
                            "Metallic", &metallic, 0.01f, 0.0f, 1.0f)) {
                        metallic = std::clamp(metallic, 0.0f, 1.0f);
                        apply_mesh_edit_with_sync(
                            "Set glTF Metallic",
                            "mesh:" + id + ":gltf_metallic",
                            [metallic](EditorMeshComponentData& mesh) {
                                if (mesh.kind != "gltf") {
                                    return false;
                                }
                                mesh.metallic = metallic;
                                mesh.material_asset_path.clear();
                                return true;
                            });
                    }
                }
            } else {
                ui.TextFormat("Mesh: %s",
                              selected_entity->mesh.name.c_str());
                if (selected_entity->mesh.albedo_texture_path.empty()) {
                    ui.Text("Albedo Texture: none");
                } else {
                    ui.TextFormat(
                        "Albedo Texture: %s",
                        selected_entity->mesh.albedo_texture_path.c_str());
                    if (ui.Button("Clear Albedo Texture")) {
                        apply_mesh_edit(
                            "Clear Albedo Texture",
                            [](EditorMeshComponentData& mesh) {
                                if (mesh.kind != "procedural") {
                                    return false;
                                }
                                mesh.albedo_texture_path.clear();
                                mesh.material_asset_path.clear();
                                return true;
                            });
                    }
                }
                Vec4 color = selected_entity->mesh.base_color;
                if (ui.ColorEdit4("Base Color", &color)) {
                    apply_mesh_edit_with_sync(
                        "Set Base Color",
                        "mesh:" + id + ":base_color",
                        [color](EditorMeshComponentData& mesh) {
                            if (mesh.kind != "procedural") {
                                return false;
                            }
                            mesh.base_color = color;
                            mesh.material_asset_path.clear();
                            return true;
                        });
                }
                float roughness = selected_entity->mesh.roughness;
                if (ui.DragFloat(
                        "Roughness", &roughness, 0.01f, 0.04f, 1.0f)) {
                    roughness = std::clamp(roughness, 0.04f, 1.0f);
                    apply_mesh_edit_with_sync(
                        "Set Roughness",
                        "mesh:" + id + ":roughness",
                        [roughness](EditorMeshComponentData& mesh) {
                            if (mesh.kind != "procedural") {
                                return false;
                            }
                            mesh.roughness = roughness;
                            mesh.material_asset_path.clear();
                            return true;
                        });
                }
                float metallic = selected_entity->mesh.metallic;
                if (ui.DragFloat(
                        "Metallic", &metallic, 0.01f, 0.0f, 1.0f)) {
                    metallic = std::clamp(metallic, 0.0f, 1.0f);
                    apply_mesh_edit_with_sync(
                        "Set Metallic",
                        "mesh:" + id + ":metallic",
                        [metallic](EditorMeshComponentData& mesh) {
                            if (mesh.kind != "procedural") {
                                return false;
                            }
                            mesh.metallic = metallic;
                            mesh.material_asset_path.clear();
                            return true;
                        });
                }
            }
            if (ui.Button("Remove MeshRenderer")) {
                ApplyDocumentEdit(
                    "Remove MeshRenderer",
                    [this, id]() {
                        return document_.RemoveMeshComponent(id);
                    });
            }
        } else if (!selected_entity->has_mesh &&
                   ui.CollapsingHeader("MeshRenderer", false)) {
            if (ui.Button("Add MeshRenderer")) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Add MeshRenderer",
                    [this, id]() {
                        return document_.AddMeshComponent(id);
                    });
            }
        }
        ui.Separator();
        if (!selected_entity->has_physics_body &&
            selected_entity->has_mesh &&
            selected_entity->mesh.kind == "procedural" &&
            ui.CollapsingHeader("PhysicsBody", true)) {
            if (ui.Button("Add Physics Body")) {
                const EditorEntityId id = selected_entity->id;
                const EditorPhysicsBodyComponentData body =
                    MakeDefaultPhysicsBody(*selected_entity);
                ApplyDocumentEdit(
                    "Add Physics Body",
                    [this, id, body]() {
                        return document_.AddPhysicsBodyComponent(id, body);
                    });
            }
        }
        if (selected_entity->has_physics_body &&
            ui.CollapsingHeader("PhysicsBody", true)) {
            const EditorEntityId id = selected_entity->id;
            auto apply_physics_body_edit =
                [this, id](std::string name, auto edit) {
                    ApplyDocumentEdit(
                        std::move(name),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_physics_body) {
                                return false;
                            }
                            EditorPhysicsBodyComponentData body =
                                entity->physics_body;
                            edit(body);
                            return document_.SetPhysicsBodyComponent(
                                id, body);
                        });
                };
            auto apply_physics_body_drag_edit =
                [this, id](
                    std::string name, std::string merge_key, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        std::move(merge_key),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_physics_body) {
                                return false;
                            }
                            EditorPhysicsBodyComponentData body =
                                entity->physics_body;
                            edit(body);
                            return document_.SetPhysicsBodyComponent(
                                id, body);
                        },
                        {});
                };

            int motion_index = PhysicsMotionToIndex(
                selected_entity->physics_body.motion_type);
            if (ui.Combo("Motion", &motion_index, kPhysicsMotionLabels)) {
                const PhysicsMotionType motion =
                    PhysicsMotionFromIndex(motion_index);
                apply_physics_body_edit(
                    "Set Physics Motion",
                    [motion](EditorPhysicsBodyComponentData& body) {
                        body.motion_type = motion;
                    });
            }

            int shape_index = PhysicsShapeToIndex(
                selected_entity->physics_body.shape_type);
            if (ui.Combo("Shape", &shape_index, kPhysicsShapeLabels)) {
                const PhysicsShapeType shape =
                    PhysicsShapeFromIndex(shape_index);
                apply_physics_body_edit(
                    "Set Physics Shape",
                    [shape](EditorPhysicsBodyComponentData& body) {
                        body.shape_type = shape;
                    });
            }

            if (selected_entity->physics_body.shape_type ==
                PhysicsShapeType::Box) {
                Vec3 half_extents =
                    selected_entity->physics_body.half_extents;
                if (ui.DragFloat3("Half Extents", &half_extents, 0.01f)) {
                    half_extents = Max(half_extents, Vec3(0.001f));
                    apply_physics_body_drag_edit(
                        "Set Physics Half Extents",
                        "physics:" + id + ":half_extents",
                        [half_extents](
                            EditorPhysicsBodyComponentData& body) {
                            body.half_extents = half_extents;
                        });
                }
            } else {
                float radius = selected_entity->physics_body.radius;
                if (ui.DragFloat("Radius", &radius, 0.01f)) {
                    radius = std::max(0.001f, radius);
                    apply_physics_body_drag_edit(
                        "Set Physics Radius",
                        "physics:" + id + ":radius",
                        [radius](EditorPhysicsBodyComponentData& body) {
                            body.radius = radius;
                        });
                }
                if (selected_entity->physics_body.shape_type !=
                    PhysicsShapeType::Sphere) {
                    float half_height =
                        selected_entity->physics_body.half_height;
                    if (ui.DragFloat(
                            "Half Height", &half_height, 0.01f)) {
                        half_height = std::max(0.001f, half_height);
                        apply_physics_body_drag_edit(
                            "Set Physics Half Height",
                            "physics:" + id + ":half_height",
                            [half_height](
                                EditorPhysicsBodyComponentData& body) {
                                body.half_height = half_height;
                            });
                    }
                }
            }

            float mass = selected_entity->physics_body.mass;
            if (ui.DragFloat("Mass", &mass, 0.1f)) {
                mass = std::max(0.0f, mass);
                apply_physics_body_drag_edit(
                    "Set Physics Mass",
                    "physics:" + id + ":mass",
                    [mass](EditorPhysicsBodyComponentData& body) {
                        body.mass = mass;
                    });
            }
            float friction = selected_entity->physics_body.friction;
            if (ui.DragFloat("Friction", &friction, 0.01f, 0.0f, 1.0f)) {
                friction = std::max(0.0f, friction);
                apply_physics_body_drag_edit(
                    "Set Physics Friction",
                    "physics:" + id + ":friction",
                    [friction](EditorPhysicsBodyComponentData& body) {
                        body.friction = friction;
                    });
            }
            float restitution = selected_entity->physics_body.restitution;
            if (ui.DragFloat(
                    "Restitution", &restitution, 0.01f, 0.0f, 1.0f)) {
                restitution = std::max(0.0f, restitution);
                apply_physics_body_drag_edit(
                    "Set Physics Restitution",
                    "physics:" + id + ":restitution",
                    [restitution](EditorPhysicsBodyComponentData& body) {
                        body.restitution = restitution;
                    });
            }
            float gravity_factor =
                selected_entity->physics_body.gravity_factor;
            if (ui.DragFloat(
                    "Gravity Factor", &gravity_factor, 0.01f)) {
                apply_physics_body_drag_edit(
                    "Set Physics Gravity Factor",
                    "physics:" + id + ":gravity_factor",
                    [gravity_factor](
                        EditorPhysicsBodyComponentData& body) {
                        body.gravity_factor = gravity_factor;
                    });
            }
            bool continuous_collision =
                selected_entity->physics_body.continuous_collision;
            if (ui.Checkbox(
                    "Continuous Collision", &continuous_collision)) {
                apply_physics_body_edit(
                    "Set Continuous Collision",
                    [continuous_collision](
                        EditorPhysicsBodyComponentData& body) {
                        body.continuous_collision =
                            continuous_collision;
                    });
            }
            bool allow_sleeping =
                selected_entity->physics_body.allow_sleeping;
            if (ui.Checkbox("Allow Sleeping", &allow_sleeping)) {
                apply_physics_body_edit(
                    "Set Allow Sleeping",
                    [allow_sleeping](
                        EditorPhysicsBodyComponentData& body) {
                        body.allow_sleeping = allow_sleeping;
                    });
            }
            if (ui.Button("Remove Physics Body")) {
                ApplyDocumentEdit(
                    "Remove Physics Body",
                    [this, id]() {
                        return document_.RemovePhysicsBodyComponent(id);
                    });
            }
        }
        ui.Separator();
        if (selected_entity->has_camera &&
            ui.CollapsingHeader("CameraComponent", true)) {
            const EditorEntityId id = selected_entity->id;
            auto apply_camera_edit =
                [this, id](std::string name, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_camera) {
                                return false;
                            }
                            EditorCameraComponentData camera =
                                entity->camera;
                            edit(camera);
                            return document_.SetCameraComponent(
                                id, camera);
                        },
                        [this, id]() {
                            return SyncRuntimeEntityCamera(id);
                        });
                };
            auto apply_camera_drag_edit =
                [this, id](
                    std::string name, std::string merge_key, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        std::move(merge_key),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_camera) {
                                return false;
                            }
                            EditorCameraComponentData camera =
                                entity->camera;
                            edit(camera);
                            return document_.SetCameraComponent(
                                id, camera);
                        },
                        [this, id]() {
                            return SyncRuntimeEntityCamera(id);
                        });
                };

            int projection_index =
                CameraProjectionToIndex(selected_entity->camera.projection);
            if (ui.Combo(
                    "Projection", &projection_index,
                    kCameraProjectionLabels)) {
                const EditorCameraProjection projection =
                    CameraProjectionFromIndex(projection_index);
                apply_camera_edit(
                    "Set Camera Projection",
                    [projection](EditorCameraComponentData& camera) {
                        camera.projection = projection;
                    });
            }
            if (selected_entity->camera.projection ==
                EditorCameraProjection::Perspective) {
                float fov_degrees = glm::degrees(selected_entity->camera.fov);
                if (ui.DragFloat(
                        "FOV", &fov_degrees, 0.5f, 1.0f, 170.0f)) {
                    const float fov =
                        Radians(std::clamp(fov_degrees, 1.0f, 170.0f));
                    apply_camera_drag_edit(
                        "Set Camera FOV",
                        "camera:" + id + ":fov",
                        [fov](EditorCameraComponentData& camera) {
                            camera.fov = fov;
                        });
                }
            } else {
                float orthographic_size =
                    selected_entity->camera.orthographic_size;
                if (ui.DragFloat(
                        "Ortho Size", &orthographic_size, 0.1f)) {
                    orthographic_size = std::max(orthographic_size, 0.001f);
                    apply_camera_drag_edit(
                        "Set Camera Ortho Size",
                        "camera:" + id + ":orthographic_size",
                        [orthographic_size](
                            EditorCameraComponentData& camera) {
                            camera.orthographic_size = orthographic_size;
                        });
                }
            }
            float near_plane = selected_entity->camera.near_plane;
            if (ui.DragFloat("Near Plane", &near_plane, 0.01f)) {
                near_plane = std::clamp(
                    near_plane, 0.001f,
                    std::max(
                        0.001f,
                        selected_entity->camera.far_plane - 0.001f));
                apply_camera_drag_edit(
                    "Set Camera Near Plane",
                    "camera:" + id + ":near_plane",
                    [near_plane](EditorCameraComponentData& camera) {
                        camera.near_plane = near_plane;
                    });
            }
            float far_plane = selected_entity->camera.far_plane;
            if (ui.DragFloat("Far Plane", &far_plane, 1.0f)) {
                far_plane = std::max(
                    far_plane, selected_entity->camera.near_plane + 0.001f);
                apply_camera_drag_edit(
                    "Set Camera Far Plane",
                    "camera:" + id + ":far_plane",
                    [far_plane](EditorCameraComponentData& camera) {
                        camera.far_plane = far_plane;
                    });
            }
            const bool is_scene_camera =
                document_.GetActiveCameraId() == selected_entity->id;
            ui.TextFormat(
                "Scene Camera: %s", is_scene_camera ? "active" : "no");
            if (!is_scene_camera) {
                if (ui.Button("Set As Scene Camera")) {
                    ApplyDocumentEdit(
                        "Set Scene Camera",
                        [this, id]() {
                            return document_.SetActiveCamera(id);
                        });
                }
            } else if (ui.Button("Clear Scene Camera")) {
                ApplyDocumentEdit(
                    "Clear Scene Camera",
                    [this]() {
                        return document_.SetActiveCamera(std::string_view{});
                    });
            }
            if (ui.Button("Use As Preview Camera")) {
                UseCameraEntityAsPreviewCamera(*selected_entity);
            }
            const bool previewing_this_scene_camera =
                viewport_scene_camera_preview_enabled_ && is_scene_camera;
            ui.BeginDisabled(previewing_this_scene_camera);
            if (ui.Button("Match To Viewport Camera") &&
                !previewing_this_scene_camera) {
                MatchCameraEntityToViewportCamera(selected_entity->id);
            }
            if (previewing_this_scene_camera) {
                ui.SetItemTooltip(
                    "Disable scene camera preview before matching it");
            }
            ui.EndDisabled();
            if (previewing_this_scene_camera) {
                ui.Text(
                    "Disable Preview Scene Camera before matching this camera");
            }
            if (ui.Button("Remove Camera Component")) {
                ApplyDocumentEdit(
                    "Remove Camera Component",
                    [this, id]() {
                        return document_.RemoveCameraComponent(id);
                    });
            }
        } else if (!selected_entity->has_camera &&
                   ui.CollapsingHeader("CameraComponent", false)) {
            if (ui.Button("Add Camera Component")) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Add Camera Component",
                    [this, id]() {
                        return document_.AddCameraComponent(id);
                    });
            }
        }
        ui.Separator();
        if (selected_entity->has_light &&
            ui.CollapsingHeader("LightComponent", true)) {
            const EditorEntityId id = selected_entity->id;
            auto apply_light_edit =
                [this, id](std::string name, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_light) {
                                return false;
                            }
                            EditorLightComponentData light =
                                entity->light;
                            edit(light);
                            return document_.SetLightComponent(id, light);
                        },
                        [this, id]() {
                            return SyncRuntimeEntityLight(id);
                        });
                };
            auto apply_light_drag_edit =
                [this, id](
                    std::string name, std::string merge_key, auto edit) {
                    ApplyDocumentEditWithRuntimeSync(
                        std::move(name),
                        std::move(merge_key),
                        [this, id, edit]() {
                            const EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_light) {
                                return false;
                            }
                            EditorLightComponentData light =
                                entity->light;
                            edit(light);
                            return document_.SetLightComponent(id, light);
                        },
                        [this, id]() {
                            return SyncRuntimeEntityLight(id);
                        });
                };

            int type_index = LightTypeToIndex(selected_entity->light.type);
            if (ui.Combo("Type", &type_index, kLightTypeLabels)) {
                const EditorLightType type = LightTypeFromIndex(type_index);
                apply_light_edit(
                    "Set Light Type",
                    [type](EditorLightComponentData& light) {
                        light.type = type;
                    });
            }
            Vec3 color = selected_entity->light.color;
            if (ui.ColorEdit3("Light Color", &color)) {
                apply_light_drag_edit(
                    "Set Light Color",
                    "light:" + id + ":color",
                    [color](EditorLightComponentData& light) {
                        light.color = color;
                    });
            }
            float intensity = selected_entity->light.intensity;
            if (ui.DragFloat("Intensity", &intensity, 0.1f)) {
                intensity = std::max(0.0f, intensity);
                apply_light_drag_edit(
                    "Set Light Intensity",
                    "light:" + id + ":intensity",
                    [intensity](EditorLightComponentData& light) {
                        light.intensity = intensity;
                    });
            }
            if (LightUsesPosition(selected_entity->light.type)) {
                Vec3 position =
                    GetEditorWorldPosition(document_, *selected_entity);
                if (ui.DragFloat3("Light Position", &position, 0.1f)) {
                    ApplyDocumentEditWithRuntimeSync(
                        "Set Light Position",
                        "light:" + id + ":position",
                        [this, id, position]() {
                            EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_light) {
                                return false;
                            }
                            EditorTransformData transform =
                                entity->transform;
                            transform.position =
                                ConvertEditorWorldPositionToLocal(
                                    document_, *entity, position);
                            return document_.SetEntityTransform(
                                id, transform);
                        },
                        [this, id]() {
                            return SyncRuntimeEntityBasics(id);
                        });
                }
            }
            if (LightUsesDirection(selected_entity->light.type)) {
                Vec3 direction = selected_entity->light.direction;
                if (ui.DragFloat3("Light Direction", &direction, 0.01f)) {
                    direction = NormalizeOrDefault(
                        direction, Vec3(0.0f, -1.0f, 0.0f));
                    apply_light_drag_edit(
                        "Set Light Direction",
                        "light:" + id + ":direction",
                        [direction](EditorLightComponentData& light) {
                            light.direction = direction;
                        });
                }
            }
            if (LightUsesRange(selected_entity->light.type)) {
                float range = selected_entity->light.range;
                if (ui.DragFloat("Range", &range, 0.1f)) {
                    range = std::max(0.0f, range);
                    apply_light_drag_edit(
                        "Set Light Range",
                        "light:" + id + ":range",
                        [range](EditorLightComponentData& light) {
                            light.range = range;
                        });
                }
            }
            if (ui.Button("Remove Light Component")) {
                ApplyDocumentEdit(
                    "Remove Light Component",
                    [this, id]() {
                        return document_.RemoveLightComponent(id);
                    });
            }
        } else if (!selected_entity->has_light &&
                   ui.CollapsingHeader("LightComponent", false)) {
            if (ui.Button("Add Light Component")) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Add Light Component",
                    [this, id]() {
                        return document_.AddLightComponent(id);
                    });
            }
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawViewportPanel(ToolUI& ui) {
    const float display_width = std::max(1.0f, ui.GetDisplayWidth());
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(304.0f, 34.0f);
    ui.SetNextWindowSize(std::max(360.0f, display_width - 648.0f),
                         std::max(220.0f, display_height - 262.0f));
    if (ui.BeginWindow("Viewport")) {
        const bool can_edit = play_session_.IsEditing();
        viewport_window_focused_ = ui.IsWindowFocused();
        ui.TextFormat(
            "Scene preview [%s]",
            std::string(EditorModeLabel(play_session_.GetMode())).c_str());
        ui.Separator();
        const float available_width =
            std::max(1.0f, ui.GetContentRegionAvailableWidth());
        const float available_height =
            std::max(1.0f, ui.GetContentRegionAvailableHeight());
        const float image_width = available_width;
        const float image_height =
            std::max(120.0f, std::min(
                available_height * 0.68f, image_width * 9.0f / 16.0f));
        const uint32_t target_width =
            std::max(1u, static_cast<uint32_t>(image_width));
        const uint32_t target_height =
            std::max(1u, static_cast<uint32_t>(image_height));
        if (EnsureViewportRenderTargets(target_width, target_height) &&
            viewport_color_target_ != INVALID_TEXTURE) {
            if (ui.Image(viewport_color_target_, image_width, image_height,
                         "EditorViewportImage")) {
                viewport_image_hovered_ = ui.IsItemHovered();
                viewport_image_active_ = ui.IsItemActive();
                viewport_image_left_clicked_ =
                    ui.IsItemClicked(MouseButton::Left);
                viewport_image_min_ = ui.GetItemRectMin();
                viewport_image_max_ = ui.GetItemRectMax();
                viewport_mouse_position_ = ui.GetMousePosition();
                const Vec2 image_size =
                    viewport_image_max_ - viewport_image_min_;
                if (image_size.x > 0.0f && image_size.y > 0.0f) {
                    viewport_mouse_uv_ = Vec2(
                        Clamp(
                            (viewport_mouse_position_.x -
                             viewport_image_min_.x) / image_size.x,
                            0.0f, 1.0f),
                        Clamp(
                            (viewport_mouse_position_.y -
                             viewport_image_min_.y) / image_size.y,
                            0.0f, 1.0f));
                }
                DrawLightOverlays(ui);
                DrawCameraFrustums(ui);
                DrawTranslateGizmo(ui);
            } else {
                ui.Text("Viewport texture is not available");
                viewport_image_hovered_ = false;
                viewport_image_active_ = false;
            }
        } else {
            ui.Text("Viewport render target is not available");
            viewport_image_hovered_ = false;
            viewport_image_active_ = false;
        }
        ui.TextFormat("Viewport: %ux%u", viewport_render_width_,
                      viewport_render_height_);
        if (viewport_image_hovered_) {
            ui.TextFormat("Mouse: %.3f %.3f",
                          viewport_mouse_uv_.x, viewport_mouse_uv_.y);
        }
        ui.TextFormat("Scene file: %s", current_scene_path_.string().c_str());
        ui.TextFormat("Camera: %.2f %.2f %.2f",
                      editor_camera_.GetPosition().x,
                      editor_camera_.GetPosition().y,
                      editor_camera_.GetPosition().z);
        if (translate_gizmo_drag_.active) {
            ui.TextFormat(
                "Translate Gizmo: %s %s",
                translate_gizmo_drag_.dragging ? "dragging" : "pending",
                GizmoAxisLabel(active_gizmo_axis_).c_str());
        } else if (hovered_gizmo_axis_ != EditorGizmoAxis::None) {
            ui.TextFormat("Translate Gizmo: hover %s",
                          GizmoAxisLabel(hovered_gizmo_axis_).c_str());
        } else {
            ui.Text("Translate Gizmo: idle");
        }
        if (light_gizmo_drag_.active) {
            ui.TextFormat(
                "Light Gizmo: %s %s",
                light_gizmo_drag_.dragging ? "dragging" : "pending",
                light_gizmo_drag_.mode == LightGizmoDragMode::Direction ?
                    "direction" : "position");
        }
        if (camera_gizmo_drag_.active) {
            ui.TextFormat(
                "Camera Gizmo: %s %s",
                camera_gizmo_drag_.dragging ? "dragging" : "pending",
                camera_gizmo_drag_.mode == CameraGizmoDragMode::Aim ?
                    "aim" : "position");
        }
        const EditorEntity* scene_camera = GetActiveSceneCameraEntity();
        ui.TextFormat("Scene Camera: %s",
                      scene_camera ? scene_camera->name.c_str() : "none");
        if (ui.Button("Frame Selection")) {
            FrameSelectedEntity();
        }
        if (viewport_scene_camera_preview_enabled_ && !scene_camera) {
            viewport_scene_camera_preview_enabled_ = false;
            AddLog("Warn", "Scene camera preview disabled: no active camera");
        }
        bool preview_scene_camera = viewport_scene_camera_preview_enabled_;
        if (ui.Checkbox("Preview Scene Camera", &preview_scene_camera)) {
            if (preview_scene_camera) {
                if (SyncEditorCameraToSceneCamera()) {
                    viewport_scene_camera_preview_enabled_ = true;
                    AddLog("Info", "Viewport locked to scene camera");
                } else {
                    viewport_scene_camera_preview_enabled_ = false;
                    AddLog("Warn", "No active scene camera to preview");
                }
            } else {
                viewport_scene_camera_preview_enabled_ = false;
                AddLog("Info", "Viewport returned to editor camera controls");
            }
        }
        ui.Separator();
        bool physics_preview = physics_preview_enabled_;
        ui.BeginDisabled(!can_edit);
        if (ui.Checkbox("Physics Preview", &physics_preview) && can_edit) {
            physics_preview_enabled_ = physics_preview;
            RebuildRuntimeScene();
            AddLog("Info", physics_preview_enabled_ ?
                "Physics preview enabled" : "Physics preview disabled");
        }
        if (!can_edit) {
            ui.SetItemTooltip("Physics is controlled by Play Mode");
        }
        ui.EndDisabled();
        if (!can_edit) {
            ui.Text("Physics: enabled for Play Mode");
        }
        ui.Separator();
        const EditorEnvironmentData& environment =
            document_.GetEnvironment();
        ui.Text("Environment");
        if (!environment.enabled || environment.path.empty()) {
            ui.Text("Environment: none");
        } else {
            ui.TextFormat("Path: %s", environment.path.c_str());
            float intensity = environment.intensity;
            ui.BeginDisabled(!can_edit);
            if (ui.DragFloat("IBL Intensity", &intensity, 0.01f) &&
                can_edit) {
                intensity = std::max(0.0f, intensity);
                EditorEnvironmentData updated = environment;
                updated.intensity = intensity;
                ApplyDocumentEditWithRuntimeSync(
                    "Set Environment Intensity",
                    "environment:intensity",
                    [this, updated]() {
                        document_.SetEnvironment(updated);
                        return true;
                    },
                    {});
            }
            if (!can_edit) {
                ui.SetItemTooltip(
                    "Environment editing is disabled in Play Mode");
            }
            bool show_skybox = environment.show_skybox;
            if (ui.Checkbox("Show Skybox", &show_skybox) && can_edit) {
                EditorEnvironmentData updated = environment;
                updated.show_skybox = show_skybox;
                ApplyDocumentEdit(
                    "Set Environment Skybox",
                    [this, updated]() {
                        document_.SetEnvironment(updated);
                        return true;
                    });
            }
            if (!can_edit) {
                ui.SetItemTooltip(
                    "Environment editing is disabled in Play Mode");
            }
            if (ui.Button("Clear Environment") && can_edit) {
                ClearEnvironment();
            }
            if (!can_edit) {
                ui.SetItemTooltip(
                    "Environment editing is disabled in Play Mode");
            }
            ui.EndDisabled();
            if (!can_edit) {
                ui.Text("Environment editing is disabled in Play Mode");
            }
        }

        std::string dropped_asset_path;
        if (can_edit && ui.BeginWindowDragDropTarget()) {
            if (ui.AcceptDragDropPayload(kEditorAssetPayloadType,
                                         &dropped_asset_path)) {
                DropAssetOnViewport(dropped_asset_path);
            }
            ui.EndDragDropTarget();
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawProjectPanel(ToolUI& ui) {
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(
        12.0f, std::max(476.0f, display_height - 314.0f));
    ui.SetNextWindowSize(420.0f, 300.0f);
    if (ui.BeginWindow("Project")) {
        const bool can_edit = play_session_.IsEditing();
        ui.TextFormat("Project: %s", project_name_.c_str());
        ui.TextFormat(
            "Mode: %s",
            std::string(EditorModeLabel(play_session_.GetMode())).c_str());
        ui.TextFormat("Project file: %s",
                      EditorProjectFilePath(project_root_).string().c_str());
        ui.TextFormat("Asset root: %s", asset_root_.string().c_str());
        ui.TextFormat("Dirty: %s", document_.IsDirty() ? "yes" : "no");
        if (!can_edit) {
            ui.Text("Stop Play Mode before project or scene file actions");
        }
        ui.InputText("Project Root", &project_root_input_);
        if (can_edit) {
            if (ui.Button("New Project")) {
                RequestProjectAction(
                    ProjectAction::NewProject,
                    NormalizeUserPath(project_root_input_));
            }
            ui.SameLine();
            if (ui.Button("Open Project")) {
                RequestProjectAction(
                    ProjectAction::OpenProject,
                    NormalizeUserPath(project_root_input_));
            }
        }

        ui.InputText("Scene Path", &scene_path_input_);
        std::filesystem::path scene_path{scene_path_input_};
        if (scene_path.is_relative()) {
            scene_path = project_root_ / scene_path;
        }
        scene_path = scene_path.lexically_normal();
        if (can_edit) {
            if (ui.Button("Save Scene As")) {
                SaveSceneAs(scene_path);
            }
            ui.SameLine();
            if (ui.Button("Load Scene Path")) {
                RequestProjectAction(
                    ProjectAction::LoadScene, {}, scene_path);
            }
        }

        if (can_edit && project_action_guard_.HasPendingAction()) {
            ui.Separator();
            const ProjectActionRequest& pending =
                project_action_guard_.GetPendingAction();
            const std::string pending_label(ProjectActionLabel(pending.action));
            ui.TextFormat("Unsaved changes before %s",
                          pending_label.c_str());
            ui.Text("Resolve the confirmation dialog to continue");
        }

        if (!project_status_message_.empty()) {
            ui.Separator();
            ui.TextFormat("Status [%s]: %s", project_status_level_.c_str(),
                          project_status_message_.c_str());
        }

        if (!recent_projects_.empty()) {
            ui.Separator();
            ui.Text("Recent Projects");
            std::string recent_to_forget;
            for (size_t index = 0; index < recent_projects_.size();
                 ++index) {
                ui.TextFormat("%zu: %s", index + 1,
                              recent_projects_[index].c_str());
                if (can_edit) {
                    const std::string button =
                        "Open Recent " + std::to_string(index + 1);
                    if (ui.Button(button)) {
                        RequestProjectAction(
                            ProjectAction::OpenProject,
                            NormalizeUserPath(recent_projects_[index]));
                    }
                    ui.SameLine();
                    const std::string forget_button =
                        "Forget Recent " + std::to_string(index + 1);
                    if (ui.Button(forget_button)) {
                        recent_to_forget = recent_projects_[index];
                    }
                }
            }
            if (!recent_to_forget.empty()) {
                RemoveRecentProject(recent_to_forget);
            }
            if (can_edit && !recent_projects_.empty()) {
                ui.Separator();
                if (ui.Button("Clear Recent Projects")) {
                    ClearRecentProjects();
                }
            }
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawPendingProjectActionModal(ToolUI& ui) {
    if (!play_session_.IsEditing() ||
        !project_action_guard_.HasPendingAction()) {
        return;
    }

    constexpr std::string_view kPopupId =
        "Unsaved Changes##project_action_modal";
    ui.OpenPopup(kPopupId);
    if (!ui.BeginPopupModal(kPopupId)) {
        return;
    }

    const ProjectActionRequest& pending =
        project_action_guard_.GetPendingAction();
    const std::string pending_label(ProjectActionLabel(pending.action));
    ui.TextFormat("Save changes before %s?", pending_label.c_str());
    ui.Text("Unsaved scene edits will be lost if you discard them.");
    if (!project_status_message_.empty()) {
        ui.Separator();
        ui.TextFormat("Status [%s]: %s", project_status_level_.c_str(),
                      project_status_message_.c_str());
    }
    ui.Separator();
    if (ui.Button("Save First")) {
        ConfirmPendingProjectAction(true);
        if (!project_action_guard_.HasPendingAction()) {
            ui.CloseCurrentPopup();
        }
    }
    ui.SameLine();
    if (ui.Button("Discard")) {
        ConfirmPendingProjectAction(false);
        if (!project_action_guard_.HasPendingAction()) {
            ui.CloseCurrentPopup();
        }
    }
    ui.SameLine();
    if (ui.Button("Cancel")) {
        project_action_guard_.Cancel();
        SetProjectStatus("Info", "Canceled project action");
        ui.CloseCurrentPopup();
    }
    ui.EndPopup();
}

void EditorApp::DrawAssetBrowserPanel(ToolUI& ui) {
    const float display_width = std::max(1.0f, ui.GetDisplayWidth());
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(12.0f, std::max(476.0f, display_height - 274.0f));
    ui.SetNextWindowSize(std::max(360.0f, display_width - 676.0f), 260.0f);
    if (ui.BeginWindow("Asset Browser")) {
        const bool can_edit = play_session_.IsEditing();
        ui.TextFormat("Root: %s", asset_root_.string().c_str());
        if (!can_edit) {
            ui.Text("Asset authoring actions are disabled in Play Mode");
        }
        if (ui.Button("Refresh")) {
            TryRefreshAssets("refreshing assets");
        }
        ui.SameLine();
        ui.BeginDisabled(!can_edit);
        if (ui.Button("New Material") && can_edit) {
            CreateMaterialAsset();
        }
        if (!can_edit) {
            ui.SetItemTooltip("Asset authoring is disabled in Play Mode");
        }
        ui.EndDisabled();
        ui.SameLine();
        ui.TextFormat("%llu assets",
                      static_cast<unsigned long long>(
                          asset_database_.GetAssets().size()));
        const bool asset_view_custom =
            !asset_search_text_.empty() ||
            asset_type_filter_ != EditorAssetType::Unknown ||
            !selected_asset_directory_.empty() ||
            !selected_asset_directory_recursive_ ||
            asset_sort_mode_ != EditorAssetSortMode::TypeThenPath ||
            asset_usage_filter_ != EditorAssetUsageFilter::All;
        if (asset_view_custom) {
            ui.SameLine();
            if (ui.Button("Reset View")) {
                asset_search_text_.clear();
                asset_type_filter_ = EditorAssetType::Unknown;
                selected_asset_directory_.clear();
                selected_asset_directory_recursive_ = true;
                asset_sort_mode_ = EditorAssetSortMode::TypeThenPath;
                asset_usage_filter_ = EditorAssetUsageFilter::All;
            }
        }
        const std::vector<EditorAssetReference> scene_asset_references =
            ResolveDocumentAssetReferences(document_, asset_database_);
        const EditorAssetReferenceIssueSummary reference_issue_summary =
            SummarizeAssetReferenceIssues(scene_asset_references);
        ui.InputText("Search", &asset_search_text_);
        ui.TextFormat("Type: %s",
                      std::string(AssetTypeFilterLabel(
                          asset_type_filter_)).c_str());
        for (EditorAssetType type : kAssetTypeFilters) {
            const bool selected = asset_type_filter_ == type;
            const std::string label =
                std::string(AssetTypeFilterLabel(type)) +
                (selected ? " *" : "");
            if (ui.Selectable(label, selected)) {
                asset_type_filter_ = type;
            }
        }
        ui.TextFormat("Sort: %s",
                      std::string(EditorAssetSortModeLabel(
                          asset_sort_mode_)).c_str());
        for (EditorAssetSortMode mode : kAssetSortModes) {
            const bool selected = asset_sort_mode_ == mode;
            const std::string label =
                std::string(EditorAssetSortModeLabel(mode)) +
                (selected ? " *" : "");
            if (ui.Selectable(label, selected)) {
                asset_sort_mode_ = mode;
            }
        }
        ui.TextFormat("Usage: %s",
                      std::string(AssetUsageFilterLabel(
                          asset_usage_filter_)).c_str());
        for (EditorAssetUsageFilter filter : kAssetUsageFilters) {
            const bool selected = asset_usage_filter_ == filter;
            const std::string label =
                std::string(AssetUsageFilterLabel(filter)) +
                (selected ? " *" : "");
            if (ui.Selectable(label, selected)) {
                asset_usage_filter_ = filter;
            }
        }
        ui.Separator();
        ui.Text("Folders");
        if (ui.Selectable("All Assets", selected_asset_directory_.empty())) {
            selected_asset_directory_.clear();
        }
        DrawAssetDirectoryTree(ui, {});
        ui.Separator();
        if (!selected_asset_directory_.empty()) {
            ui.TextFormat("Folder: %s", selected_asset_directory_.c_str());
            bool include_subfolders = selected_asset_directory_recursive_;
            if (ui.Checkbox("Include Subfolders", &include_subfolders)) {
                selected_asset_directory_recursive_ = include_subfolders;
            }
        }

        const std::vector<const EditorAssetRecord*> scanned_assets =
            asset_database_.Filter(
                asset_search_text_, asset_type_filter_,
                selected_asset_directory_,
                selected_asset_directory_recursive_);
        std::vector<const EditorAssetRecord*> assets =
            FilterAssetRecordsByUsage(scanned_assets, scene_asset_references,
                                      asset_usage_filter_);
        assets = SortAssetRecords(std::move(assets), asset_sort_mode_);
        ui.TextFormat("Showing: %llu",
                      static_cast<unsigned long long>(assets.size()));
        if (asset_database_.GetAssets().empty()) {
            ui.Text("No supported assets found");
        } else if (scanned_assets.empty()) {
            ui.Text("No assets match the current search or folder");
        } else if (assets.empty()) {
            ui.Text("No assets match the current usage filter");
        }
        if (!assets.empty()) {
            if (ui.BeginChild("asset_browser_asset_list", 0.0f,
                              kAssetBrowserAssetListHeight)) {
                if (ui.BeginTable("asset_browser_assets", 4)) {
                    ui.TableSetupColumn("Type");
                    ui.TableSetupColumn("Path");
                    ui.TableSetupColumn("Size");
                    ui.TableSetupColumn("Issues");
                    ui.TableHeadersRow();
                    for (const EditorAssetRecord* asset : assets) {
                        if (!asset) {
                            continue;
                        }

                        const EditorAssetUsageSummary usage =
                            SummarizeAssetUsage(asset->relative_path,
                                                asset->type,
                                                scene_asset_references);
                        const bool selected =
                            selected_asset_path_ == asset->relative_path;
                        ui.TableNextRow();
                        ui.TableNextColumn();
                        ui.Text(AssetDatabase::TypeName(asset->type));
                        ui.TableNextColumn();
                        const std::string label =
                            asset->relative_path +
                            "##asset_browser_asset_" + asset->relative_path;
                        if (ui.Selectable(label, selected)) {
                            if (selected_asset_path_ != asset->relative_path) {
                                TrySelectAssetInBrowser(
                                    asset->relative_path,
                                    "selecting another asset");
                            }
                        }
                        if (can_edit &&
                            ui.BeginDragDropSource(kEditorAssetPayloadType,
                                                   asset->relative_path)) {
                            ui.TextFormat(
                                "[%s] %s",
                                AssetDatabase::TypeName(asset->type).c_str(),
                                asset->relative_path.c_str());
                            ui.EndDragDropSource();
                        }
                        ui.TableNextColumn();
                        ui.Text(FormatAssetSize(asset->size_bytes));
                        ui.TableNextColumn();
                        if (usage.issue_count > 0) {
                            ui.TextFormat(
                                "%llu",
                                static_cast<unsigned long long>(
                                    usage.issue_count));
                        } else {
                            ui.Text("-");
                        }
                    }
                    ui.EndTable();
                }
            }
            ui.EndChild();
        }

        const auto selected_it = std::find_if(
            asset_database_.GetAssets().begin(),
            asset_database_.GetAssets().end(),
            [this](const EditorAssetRecord& asset) {
                return asset.relative_path == selected_asset_path_;
            });
        if (selected_it != asset_database_.GetAssets().end()) {
            ui.Separator();
            ui.TextFormat("Selected: %s",
                          selected_it->relative_path.c_str());
            ui.TextFormat("Type: %s",
                          AssetDatabase::TypeName(selected_it->type).c_str());
            if (const EditorAssetManifestEntry* manifest_entry =
                    asset_manifest_.FindByPath(selected_it->relative_path)) {
                ui.TextFormat("GUID: %s", manifest_entry->guid.c_str());
            } else {
                ui.Text("GUID: not in manifest");
            }
            DrawAssetImportSettings(ui, *selected_it, can_edit);
            ui.TextFormat("Status: %s",
                          AssetFileStatus(*selected_it).c_str());
            ui.TextFormat("Size: %s",
                          FormatAssetSize(selected_it->size_bytes).c_str());
            ui.TextFormat("Modified: %s",
                          FormatAssetModifiedTime(*selected_it).c_str());
            if (!selected_it->directory.empty()) {
                ui.TextFormat("Folder: %s",
                              selected_it->directory.c_str());
            }
            ui.TextFormat("Absolute: %s",
                          selected_it->absolute_path.string().c_str());
            DrawSelectedAssetPreview(ui, *selected_it);
            DrawSelectedAssetValidation(ui, *selected_it);
            const EditorAssetUsageSummary usage =
                SummarizeAssetUsage(
                    selected_it->relative_path, selected_it->type,
                    scene_asset_references);
            if (usage.references.empty()) {
                ui.Text("Scene Usage: unused");
            } else {
                ui.TextFormat(
                    "Scene Usage: %llu references (%llu issues)",
                    static_cast<unsigned long long>(usage.references.size()),
                    static_cast<unsigned long long>(usage.issue_count));
                for (const EditorAssetReference& reference :
                     usage.references) {
                    ui.TextFormat(
                        "  %s: %s [%s, %s]",
                        reference.usage_label.c_str(),
                        reference.source_label.c_str(),
                        AssetReferenceStatus(reference).c_str(),
                        AssetReferenceCatalogStatus(reference).c_str());
                    const std::string suggestion =
                        AssetReferenceSuggestion(reference);
                    if (!suggestion.empty()) {
                        ui.TextFormat("    Suggestion: %s",
                                      suggestion.c_str());
                    }
                    if (can_edit && CanClearAssetReference(reference)) {
                        const std::string button_label =
                            std::string(
                                AssetReferenceClearLabel(reference)) +
                            "##asset_usage_clear_" +
                            reference.source_entity_id + "_" +
                            reference.relative_path + "_" +
                            reference.usage_label;
                        if (ui.Button(button_label)) {
                            ClearAssetReference(reference);
                        }
                    }
                    if (!reference.source_entity_id.empty()) {
                        const std::string button_label =
                            "Select Source##asset_usage_source_" +
                            reference.source_entity_id + "_" +
                            reference.relative_path + "_" +
                            reference.usage_label;
                        if (ui.Button(button_label)) {
                            selected_entity_id_ = reference.source_entity_id;
                        }
                    }
                }
            }
            const std::vector<const EditorAssetDependencyEdge*> dependencies =
                FindAssetDependencies(asset_dependency_graph_,
                                      selected_it->relative_path);
            const std::vector<const EditorAssetDependencyEdge*> dependents =
                FindAssetDependents(asset_dependency_graph_,
                                    selected_it->relative_path);
            size_t dependency_diagnostics = 0;
            for (const EditorAssetDependencyDiagnostic& diagnostic :
                 asset_dependency_graph_.diagnostics) {
                if (diagnostic.source_path != selected_it->relative_path) {
                    continue;
                }
                ++dependency_diagnostics;
                if (dependency_diagnostics == 1) {
                    ui.Text("Asset Dependency Diagnostics");
                }
                ui.TextFormat("  %s", diagnostic.message.c_str());
            }
            if (!dependencies.empty() || !dependents.empty() ||
                selected_it->type == EditorAssetType::Material ||
                selected_it->type == EditorAssetType::Texture) {
                ui.TextFormat(
                    "Asset Dependencies: %llu",
                    static_cast<unsigned long long>(dependencies.size()));
                if (dependencies.empty() &&
                    selected_it->type == EditorAssetType::Material &&
                    dependency_diagnostics == 0) {
                    ui.Text("  none");
                }
                for (const EditorAssetDependencyEdge* edge :
                     dependencies) {
                    if (!edge) {
                        continue;
                    }
                    const EditorAssetReference& target = edge->target;
                    ui.TextFormat(
                        "  %s: %s [%s, %s]",
                        target.usage_label.c_str(),
                        target.relative_path.c_str(),
                        AssetReferenceStatus(target).c_str(),
                        AssetReferenceCatalogStatus(target).c_str());
                    const std::string suggestion =
                        AssetReferenceSuggestion(target);
                    if (!suggestion.empty()) {
                        ui.TextFormat("    Suggestion: %s",
                                      suggestion.c_str());
                    }
                    if (target.indexed_by_asset_database) {
                        const std::string button_label =
                            "Select Dependency##asset_dependency_target_" +
                            edge->source_path + "_" + target.relative_path;
                        if (ui.Button(button_label)) {
                            TrySelectAssetInBrowser(
                                target.relative_path,
                                "selecting an asset dependency");
                        }
                    }
                }
                ui.TextFormat(
                    "Asset Dependents: %llu",
                    static_cast<unsigned long long>(dependents.size()));
                if (dependents.empty() &&
                    selected_it->type == EditorAssetType::Texture) {
                    ui.Text("  none");
                }
                for (const EditorAssetDependencyEdge* edge : dependents) {
                    if (!edge) {
                        continue;
                    }
                    ui.TextFormat(
                        "  %s uses as %s",
                        edge->source_path.c_str(),
                        edge->target.usage_label.c_str());
                    const std::string button_label =
                        "Select Dependent##asset_dependency_source_" +
                        edge->source_path + "_" +
                        edge->target.relative_path;
                    if (ui.Button(button_label)) {
                        TrySelectAssetInBrowser(
                            edge->source_path,
                            "selecting an asset dependent");
                    }
                }
            }
            if (selected_it->type == EditorAssetType::GLTF) {
                ui.BeginDisabled(!can_edit);
                if (ui.Button("Create glTF Entity") && can_edit) {
                    CreateEntityFromAsset(*selected_it);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Scene editing is disabled in Play Mode");
                }
                if (ui.Button("Apply glTF to Selection") && can_edit) {
                    ApplyGLTFAssetToSelection(*selected_it);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Scene editing is disabled in Play Mode");
                }
                ui.EndDisabled();
            } else if (selected_it->type == EditorAssetType::Texture) {
                ui.BeginDisabled(!can_edit);
                if (ui.Button("Apply Texture to Selection") && can_edit) {
                    ApplyTextureAssetToSelection(*selected_it);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Scene editing is disabled in Play Mode");
                }
                if (ui.Button("Create Material From Texture") && can_edit) {
                    CreateMaterialAssetFromTexture(*selected_it);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Asset authoring is disabled in Play Mode");
                }
                ui.EndDisabled();
            } else if (selected_it->type == EditorAssetType::Material) {
                const bool material_dirty =
                    asset_preview_.attempted &&
                    asset_preview_.relative_path ==
                        selected_it->relative_path &&
                    asset_preview_.type == EditorAssetType::Material &&
                    asset_preview_.material_dirty;
                const EditorMaterialAssetDraftActionDecision apply_decision =
                    DecideMaterialAssetDraftAction(
                        EditorMaterialAssetDraftAction::ApplyToSelection,
                        material_dirty, can_edit);
                ui.BeginDisabled(!apply_decision.enabled);
                if (ui.Button("Apply Material to Selection") &&
                    apply_decision.enabled) {
                    ApplyMaterialAssetToSelection(*selected_it);
                }
                if (!apply_decision.enabled &&
                    !apply_decision.disabled_tooltip.empty()) {
                    ui.SetItemTooltip(apply_decision.disabled_tooltip);
                }
                ui.EndDisabled();
                if (!apply_decision.inline_message.empty()) {
                    ui.Text(apply_decision.inline_message);
                }
                const EditorMaterialAssetDraftActionDecision duplicate_decision =
                    DecideMaterialAssetDraftAction(
                        EditorMaterialAssetDraftAction::DuplicateMaterialAsset,
                        material_dirty);
                const bool duplicate_enabled =
                    can_edit && duplicate_decision.enabled;
                ui.BeginDisabled(!duplicate_enabled);
                if (ui.Button("Duplicate Material") && duplicate_enabled) {
                    DuplicateMaterialAsset(*selected_it);
                }
                if (!duplicate_enabled) {
                    if (!can_edit) {
                        ui.SetItemTooltip(
                            "Asset authoring is disabled in Play Mode");
                    } else if (!duplicate_decision.disabled_tooltip.empty()) {
                        ui.SetItemTooltip(
                            duplicate_decision.disabled_tooltip);
                    }
                }
                ui.EndDisabled();
                if (can_edit &&
                    !duplicate_decision.inline_message.empty()) {
                    ui.Text(duplicate_decision.inline_message);
                }
            } else if (selected_it->type == EditorAssetType::Environment) {
                ui.BeginDisabled(!can_edit);
                if (ui.Button("Apply Environment") && can_edit) {
                    ApplyEnvironmentAsset(*selected_it);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Scene editing is disabled in Play Mode");
                }
                ui.EndDisabled();
            } else if (selected_it->type == EditorAssetType::Scene) {
                ui.BeginDisabled(!can_edit);
                if (ui.Button("Load Scene Asset") && can_edit) {
                    RequestProjectAction(ProjectAction::LoadScene, {},
                                         selected_it->absolute_path);
                }
                if (!can_edit) {
                    ui.SetItemTooltip(
                        "Scene loading is disabled in Play Mode");
                }
                ui.EndDisabled();
            } else {
                ui.Text("Creation from this asset type is planned");
            }
        } else if (!selected_asset_path_.empty()) {
            const auto selected_reference_it = std::find_if(
                scene_asset_references.begin(),
                scene_asset_references.end(),
                [this](const EditorAssetReference& reference) {
                    return reference.relative_path == selected_asset_path_;
                });
            if (selected_reference_it != scene_asset_references.end()) {
                ui.Separator();
                ui.TextFormat("Selected: %s",
                              selected_reference_it->relative_path.c_str());
                ui.TextFormat(
                    "Type: %s",
                    AssetDatabase::TypeName(
                        selected_reference_it->type).c_str());
                ui.TextFormat(
                    "Status: %s",
                    AssetReferenceStatus(*selected_reference_it).c_str());
                ui.TextFormat("Diagnostic: %s",
                              selected_reference_it->diagnostic.c_str());
                ui.TextFormat(
                    "Index: %s",
                    AssetReferenceCatalogStatus(
                        *selected_reference_it).c_str());
                ui.TextFormat(
                    "Index Diagnostic: %s",
                    selected_reference_it->catalog_diagnostic.c_str());
                const std::string suggestion =
                    AssetReferenceSuggestion(*selected_reference_it);
                if (!suggestion.empty()) {
                    ui.TextFormat("Suggestion: %s", suggestion.c_str());
                }
                if (can_edit &&
                    CanClearAssetReference(*selected_reference_it)) {
                    const std::string button_label =
                        std::string(AssetReferenceClearLabel(
                            *selected_reference_it)) +
                        "##asset_reference_clear_" +
                        selected_reference_it->source_entity_id + "_" +
                        selected_reference_it->relative_path + "_" +
                        selected_reference_it->usage_label;
                    if (ui.Button(button_label)) {
                        ClearAssetReference(*selected_reference_it);
                    }
                }
                if (selected_reference_it->indexed_by_asset_database) {
                    ui.TextFormat(
                        "Indexed Type: %s",
                        AssetDatabase::TypeName(
                            selected_reference_it->indexed_type).c_str());
                }
                ui.TextFormat("Usage: %s",
                              selected_reference_it->usage_label.c_str());
                ui.TextFormat("Source: %s",
                              selected_reference_it->source_label.c_str());
                if (!selected_reference_it->source_entity_id.empty()) {
                    ui.TextFormat(
                        "Source Id: %s",
                        selected_reference_it->source_entity_id.c_str());
                    const std::string button_label =
                        "Select Source##asset_reference_source_" +
                        selected_reference_it->source_entity_id + "_" +
                        selected_reference_it->relative_path + "_" +
                        selected_reference_it->usage_label;
                    if (ui.Button(button_label)) {
                        selected_entity_id_ =
                            selected_reference_it->source_entity_id;
                    }
                }
                ui.TextFormat(
                    "Inside Asset Root: %s",
                    selected_reference_it->inside_asset_root ? "yes" : "no");
                ui.TextFormat(
                    "Absolute: %s",
                    selected_reference_it->absolute_path.string().c_str());
            }
        }

        ui.Separator();
        ui.TextFormat(
            "Diagnostics: %llu references, %llu issues",
            static_cast<unsigned long long>(
                reference_issue_summary.total_count),
            static_cast<unsigned long long>(
                reference_issue_summary.issue_count));
        ui.TextFormat(
            "Missing: %llu",
            static_cast<unsigned long long>(
                reference_issue_summary.missing_count));
        ui.TextFormat(
            "Outside Root: %llu",
            static_cast<unsigned long long>(
                reference_issue_summary.outside_asset_root_count));
        ui.TextFormat(
            "Not Indexed: %llu",
            static_cast<unsigned long long>(
                reference_issue_summary.not_indexed_count));
        ui.TextFormat(
            "Type Mismatch: %llu",
            static_cast<unsigned long long>(
                reference_issue_summary.type_mismatch_count));
        ui.Separator();
        ui.TextFormat(
            "Scene References: %llu (%llu issues)",
            static_cast<unsigned long long>(
                reference_issue_summary.total_count),
            static_cast<unsigned long long>(
                reference_issue_summary.issue_count));
        ui.TextFormat(
            "Reference Filter: %s",
            std::string(AssetReferenceFilterLabel(
                asset_reference_filter_)).c_str());
        for (EditorAssetReferenceFilter filter : kAssetReferenceFilters) {
            const bool selected = asset_reference_filter_ == filter;
            const std::string label =
                std::string(AssetReferenceFilterLabel(filter)) +
                (selected ? " *" : "");
            if (ui.Selectable(label, selected)) {
                asset_reference_filter_ = filter;
            }
        }
        const size_t clearable_broken_reference_count =
            CountClearableBrokenAssetReferences(
                scene_asset_references, asset_reference_filter_);
        if (can_edit && clearable_broken_reference_count > 0) {
            ui.TextFormat(
                "Clearable Broken: %llu",
                static_cast<unsigned long long>(
                    clearable_broken_reference_count));
            if (ui.Button("Clear Filtered Broken References")) {
                ClearBrokenAssetReferences(scene_asset_references,
                                           asset_reference_filter_);
            }
        }

        const std::vector<const EditorAssetReference*>
            displayed_scene_references =
                FilterAssetReferences(scene_asset_references,
                                      asset_reference_filter_);
        ui.TextFormat(
            "Showing References: %llu",
            static_cast<unsigned long long>(
                displayed_scene_references.size()));
        if (scene_asset_references.empty()) {
            ui.Text("No scene asset references");
        } else if (displayed_scene_references.empty()) {
            ui.Text("No scene references match the current filter");
        }
        if (!displayed_scene_references.empty()) {
            if (ui.BeginChild("asset_browser_scene_references", 0.0f,
                              kAssetBrowserReferenceListHeight)) {
                for (const EditorAssetReference* reference_ptr :
                     displayed_scene_references) {
                    if (!reference_ptr) {
                        continue;
                    }
                    const EditorAssetReference& reference = *reference_ptr;
                    const bool selected =
                        selected_asset_path_ == reference.relative_path;
                    const std::string label =
                        "[" + AssetReferenceStatus(reference) + "] " +
                        "[" + AssetReferenceCatalogStatus(reference) + "] " +
                        "[" + AssetDatabase::TypeName(reference.type) +
                        "] " + reference.relative_path +
                        "##scene_reference_" + reference.relative_path + "_" +
                        reference.usage_label + "_" +
                        reference.source_entity_id;
                    if (ui.Selectable(label, selected)) {
                        if (selected_asset_path_ != reference.relative_path) {
                            TrySelectAssetInBrowser(
                                reference.relative_path,
                                "selecting a scene reference");
                        }
                    }
                    ui.TextFormat("  %s: %s",
                                  reference.usage_label.c_str(),
                                  reference.source_label.c_str());
                    const std::string suggestion =
                        AssetReferenceSuggestion(reference);
                    if (!suggestion.empty()) {
                        ui.TextFormat("  Suggestion: %s",
                                      suggestion.c_str());
                    }
                    if (can_edit && CanClearAssetReference(reference)) {
                        const std::string button_label =
                            std::string(AssetReferenceClearLabel(reference)) +
                            "##scene_reference_clear_" +
                            reference.source_entity_id + "_" +
                            reference.relative_path + "_" +
                            reference.usage_label;
                        if (ui.Button(button_label)) {
                            ClearAssetReference(reference);
                        }
                    }
                }
            }
            ui.EndChild();
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawAssetImportSettings(
    ToolUI& ui, const EditorAssetRecord& asset, bool can_edit) {
    EditorAssetImportSettingsEntry* import_settings =
        asset_import_settings_.FindByPath(asset.relative_path);
    if (!import_settings) {
        ui.Text("Import Settings: not cached");
        return;
    }

    ui.Text("Import Settings");
    bool changed = false;
    bool reset_requested = false;

    const bool editable =
        can_edit && (asset.type == EditorAssetType::Texture ||
                     asset.type == EditorAssetType::GLTF ||
                     asset.type == EditorAssetType::Environment);
    ui.BeginDisabled(!editable);
    if (asset.type == EditorAssetType::Texture) {
        bool srgb = import_settings->texture_srgb;
        if (ui.Checkbox("sRGB##asset_import_settings_srgb", &srgb)) {
            import_settings->texture_srgb = srgb;
            changed = true;
        }
        bool mipmaps = import_settings->texture_generate_mipmaps;
        if (ui.Checkbox("Generate Mipmaps##asset_import_settings_mips",
                        &mipmaps)) {
            import_settings->texture_generate_mipmaps = mipmaps;
            changed = true;
        }
    } else if (asset.type == EditorAssetType::GLTF) {
        float scale = import_settings->gltf_scale;
        if (ui.DragFloat("Scale##asset_import_settings_gltf_scale",
                         &scale, 0.01f, 0.001f, 1000.0f)) {
            import_settings->gltf_scale =
                std::clamp(scale, 0.001f, 1000.0f);
            changed = true;
        }
        bool import_materials = import_settings->gltf_import_materials;
        if (ui.Checkbox("Import Materials##asset_import_settings_gltf_mat",
                        &import_materials)) {
            import_settings->gltf_import_materials = import_materials;
            changed = true;
        }
        bool import_animations = import_settings->gltf_import_animations;
        if (ui.Checkbox("Import Animations##asset_import_settings_gltf_anim",
                        &import_animations)) {
            import_settings->gltf_import_animations = import_animations;
            changed = true;
        }
        bool generate_colliders = import_settings->gltf_generate_colliders;
        if (ui.Checkbox("Generate Colliders##asset_import_settings_gltf_col",
                        &generate_colliders)) {
            import_settings->gltf_generate_colliders =
                generate_colliders;
            changed = true;
        }
    } else if (asset.type == EditorAssetType::Environment) {
        int cube_face_size =
            static_cast<int>(import_settings->environment_cube_face_size);
        if (ui.InputInt("Cube Face Size##asset_import_settings_env_size",
                        &cube_face_size, 16, 128)) {
            cube_face_size = std::clamp(cube_face_size, 16, 8192);
            import_settings->environment_cube_face_size =
                static_cast<uint32_t>(cube_face_size);
            changed = true;
        }
    } else {
        ui.Text("  default");
    }

    if (editable) {
        if (ui.Button("Reset Import Settings")) {
            reset_requested = true;
        }
    }
    ui.EndDisabled();
    if (!editable && asset.type != EditorAssetType::Scene &&
        asset.type != EditorAssetType::Material &&
        asset.type != EditorAssetType::Shader &&
        asset.type != EditorAssetType::ShaderSource) {
        ui.SetItemTooltip("Asset editing is disabled in Play Mode");
    }

    if (reset_requested &&
        asset_import_settings_.ResetToDefaults(asset)) {
        if (SaveAssetImportSettings("resetting import settings")) {
            asset_preview_cache_.Invalidate(asset.relative_path, asset.type);
            ResetAssetPreview();
            ResetAssetValidation();
        }
        return;
    }
    if (changed) {
        if (SaveAssetImportSettings("editing import settings")) {
            asset_preview_cache_.Invalidate(asset.relative_path, asset.type);
            ResetAssetPreview();
            ResetAssetValidation();
        }
    }
}

void EditorApp::DrawSelectedAssetPreview(ToolUI& ui,
                                         const EditorAssetRecord& asset) {
    ui.Separator();
    ui.Text("Preview");

    if (asset.type == EditorAssetType::GLTF) {
        DrawSelectedGLTFAssetPreview(ui, asset);
        return;
    }
    if (asset.type == EditorAssetType::Material) {
        DrawSelectedMaterialAssetPreview(ui, asset);
        return;
    }
    if (asset.type == EditorAssetType::Scene) {
        DrawSelectedSceneAssetPreview(ui, asset);
        return;
    }
    if (asset.type == EditorAssetType::Shader ||
        asset.type == EditorAssetType::ShaderSource) {
        DrawSelectedShaderAssetPreview(ui, asset);
        return;
    }

    if (!CanPreviewAssetAsImage(asset.type)) {
        ui.Text("No preview for this asset type");
        return;
    }

    if (asset.type == EditorAssetType::Environment) {
        ui.Text("Equirectangular source");
    }

    if (!EnsureSelectedImageAssetPreview(asset)) {
        ui.TextFormat("%s", asset_preview_.status.c_str());
        return;
    }

    const float available_width =
        std::max(1.0f, ui.GetContentRegionAvailableWidth());
    const EditorAssetPreviewSize preview_size =
        FitAssetPreviewImage(
            asset_preview_.width, asset_preview_.height,
            std::min(available_width, 220.0f), 132.0f);
    if (preview_size.width <= 0.0f || preview_size.height <= 0.0f) {
        ui.Text("Preview area is unavailable");
        return;
    }

    const std::string item_id = "asset_preview_" + asset.relative_path;
    if (!ui.Image(asset_preview_.texture, preview_size.width,
                  preview_size.height, item_id)) {
        ui.Text("Preview texture is unavailable");
        return;
    }
    if (asset_preview_.width > 0 && asset_preview_.height > 0) {
        ui.TextFormat("%ux%u", asset_preview_.width,
                      asset_preview_.height);
    }
}

void EditorApp::DrawSelectedGLTFAssetPreview(
    ToolUI& ui,
    const EditorAssetRecord& asset) {
    if (!EnsureSelectedGLTFAssetPreview(asset)) {
        ui.TextFormat("%s", asset_preview_.status.c_str());
        return;
    }

    ui.Text("Bounds preview");
    const float available_width =
        std::max(1.0f, ui.GetContentRegionAvailableWidth());
    const float preview_width = std::min(available_width, 220.0f);
    const float preview_height = 132.0f;
    const Vec3 bounds_min =
        asset_preview_.has_bounds ? asset_preview_.bounds_min
                                  : Vec3(-0.5f);
    const Vec3 bounds_max =
        asset_preview_.has_bounds ? asset_preview_.bounds_max
                                  : Vec3(0.5f);
    const EditorAssetBoundsPreview bounds_preview =
        ProjectAssetBoundsPreview(bounds_min.x, bounds_min.y, bounds_min.z,
                                  bounds_max.x, bounds_max.y, bounds_max.z,
                                  preview_width, preview_height, 14.0f);
    if (!bounds_preview.valid) {
        ui.Text("Preview area is unavailable");
        return;
    }

    const std::string item_id = "gltf_asset_preview_" + asset.relative_path;
    if (!ui.Canvas(item_id, preview_width, preview_height)) {
        ui.Text("Preview canvas is unavailable");
        return;
    }

    const Vec2 item_min = ui.GetItemRectMin();
    const Vec2 item_max = ui.GetItemRectMax();
    const Vec4 border_color(0.22f, 0.28f, 0.34f, 1.0f);
    const Vec4 edge_color(0.45f, 0.73f, 0.95f, 0.95f);
    ui.DrawLine(item_min, Vec2(item_max.x, item_min.y),
                border_color, 1.0f);
    ui.DrawLine(Vec2(item_max.x, item_min.y), item_max,
                border_color, 1.0f);
    ui.DrawLine(item_max, Vec2(item_min.x, item_max.y),
                border_color, 1.0f);
    ui.DrawLine(Vec2(item_min.x, item_max.y), item_min,
                border_color, 1.0f);

    for (const auto& edge : kAssetPreviewBoundsEdges) {
        const EditorAssetBoundsPreviewPoint& from_corner =
            bounds_preview.corners[edge[0]];
        const EditorAssetBoundsPreviewPoint& to_corner =
            bounds_preview.corners[edge[1]];
        const Vec2 from =
            item_min + Vec2(from_corner.x, from_corner.y);
        const Vec2 to = item_min + Vec2(to_corner.x, to_corner.y);
        ui.DrawLine(from, to, edge_color, 2.0f);
    }
    for (const EditorAssetBoundsPreviewPoint& corner :
         bounds_preview.corners) {
        ui.DrawCircleFilled(item_min + Vec2(corner.x, corner.y), 2.0f,
                            Vec4(0.75f, 0.88f, 1.0f, 0.95f));
    }

    ui.TextFormat("%u meshes (%u instances)",
                  asset_preview_.mesh_count,
                  asset_preview_.mesh_instance_count);
    ui.TextFormat("%u materials, %u textures, %u nodes",
                  asset_preview_.material_count,
                  asset_preview_.texture_count,
                  asset_preview_.node_count);
    if (asset_preview_.animation_count > 0) {
        ui.TextFormat("%u animations", asset_preview_.animation_count);
    }
    if (asset_preview_.has_bounds) {
        const Vec3 extent =
            asset_preview_.bounds_max - asset_preview_.bounds_min;
        ui.TextFormat("Bounds %.2f x %.2f x %.2f",
                      extent.x, extent.y, extent.z);
    } else {
        ui.Text("No model bounds reported");
    }
}

void EditorApp::DrawSelectedMaterialAssetPreview(
    ToolUI& ui,
    const EditorAssetRecord& asset) {
    if (!EnsureSelectedMaterialAssetPreview(asset)) {
        ui.TextFormat("%s", asset_preview_.status.c_str());
        return;
    }

    ui.TextFormat("Material: %s", asset_preview_.material_name.c_str());
    const float available_width =
        std::max(1.0f, ui.GetContentRegionAvailableWidth());
    const float swatch_width = std::min(available_width, 92.0f);
    const float swatch_height = 34.0f;
    const std::string item_id =
        "material_asset_preview_" + asset.relative_path;
    if (ui.Canvas(item_id, swatch_width, swatch_height)) {
        const Vec2 item_min = ui.GetItemRectMin();
        const Vec2 item_max = ui.GetItemRectMax();
        const Vec4 border_color(0.22f, 0.28f, 0.34f, 1.0f);
        ui.DrawLine(item_min, Vec2(item_max.x, item_min.y),
                    border_color, 1.0f);
        ui.DrawLine(Vec2(item_max.x, item_min.y), item_max,
                    border_color, 1.0f);
        ui.DrawLine(item_max, Vec2(item_min.x, item_max.y),
                    border_color, 1.0f);
        ui.DrawLine(Vec2(item_min.x, item_max.y), item_min,
                    border_color, 1.0f);
        ui.DrawCircleFilled(
            Vec2((item_min.x + item_max.x) * 0.5f,
                 (item_min.y + item_max.y) * 0.5f),
            std::min(swatch_width, swatch_height) * 0.35f,
            asset_preview_.material_base_color);
    }
    ui.TextFormat("Base Color %.2f %.2f %.2f %.2f",
                  asset_preview_.material_base_color.x,
                  asset_preview_.material_base_color.y,
                  asset_preview_.material_base_color.z,
                  asset_preview_.material_base_color.w);
    ui.TextFormat("Roughness %.2f, Metallic %.2f",
                  asset_preview_.material_roughness,
                  asset_preview_.material_metallic);
    if (asset_preview_.material_albedo_texture_path.empty()) {
        ui.Text("Albedo Texture: none");
    } else {
        ui.TextFormat("Albedo Texture: %s",
                      asset_preview_.material_albedo_texture_path.c_str());
        if (EnsureMaterialAlbedoTexturePreview()) {
            const EditorAssetPreviewSize albedo_size =
                FitAssetPreviewImage(
                    asset_preview_.width, asset_preview_.height,
                    std::min(available_width, 140.0f), 86.0f);
            const std::string albedo_item_id =
                "material_albedo_preview_" + asset.relative_path;
            if (albedo_size.width > 0.0f && albedo_size.height > 0.0f &&
                ui.Image(asset_preview_.texture, albedo_size.width,
                         albedo_size.height, albedo_item_id)) {
                ui.TextFormat("Albedo %ux%u",
                              asset_preview_.width,
                              asset_preview_.height);
            }
        } else if (!asset_preview_.material_albedo_preview_status.empty()) {
            ui.TextFormat(
                "%s",
                asset_preview_.material_albedo_preview_status.c_str());
        }
    }

    ui.Separator();
    if (ui.InputText("Name", &asset_preview_.material_name)) {
        asset_preview_.material_dirty = true;
    }
    Vec4 base_color = asset_preview_.material_base_color;
    if (ui.ColorEdit4("Base Color", &base_color)) {
        asset_preview_.material_base_color = base_color;
        asset_preview_.material_dirty = true;
    }
    float roughness = asset_preview_.material_roughness;
    if (ui.DragFloat("Roughness", &roughness, 0.01f, 0.04f, 1.0f)) {
        asset_preview_.material_roughness =
            std::clamp(roughness, 0.04f, 1.0f);
        asset_preview_.material_dirty = true;
    }
    float metallic = asset_preview_.material_metallic;
    if (ui.DragFloat("Metallic", &metallic, 0.01f, 0.0f, 1.0f)) {
        asset_preview_.material_metallic =
            std::clamp(metallic, 0.0f, 1.0f);
        asset_preview_.material_dirty = true;
    }
    if (ui.InputText("Albedo Texture",
                     &asset_preview_.material_albedo_texture_path)) {
        asset_preview_.material_dirty = true;
    }
    if (play_session_.IsEditing() && ui.BeginDragDropTarget()) {
        std::string dropped_asset_path;
        if (ui.AcceptDragDropPayload(kEditorAssetPayloadType,
                                     &dropped_asset_path)) {
            const auto dropped_it = std::find_if(
                asset_database_.GetAssets().begin(),
                asset_database_.GetAssets().end(),
                [&dropped_asset_path](const EditorAssetRecord& candidate) {
                    return candidate.relative_path == dropped_asset_path;
                });
            if (dropped_it == asset_database_.GetAssets().end()) {
                AddLog("Warn",
                       "Dropped asset is not in the current asset scan: " +
                           dropped_asset_path);
            } else if (dropped_it->type != EditorAssetType::Texture) {
                AddLog("Info",
                       "Only Texture assets can be assigned as material albedo");
            } else {
                asset_preview_.material_albedo_texture_path =
                    GameResourceIdentifier(dropped_it->relative_path);
                asset_preview_.material_dirty = true;
                asset_preview_.material_edit_status =
                    "Assigned albedo texture: " + dropped_it->relative_path;
            }
        }
        ui.EndDragDropTarget();
    }
    if (!asset_preview_.material_albedo_texture_path.empty()) {
        if (ui.Button("Clear Albedo Texture")) {
            asset_preview_.material_albedo_texture_path.clear();
            asset_preview_.material_dirty = true;
            asset_preview_.material_albedo_preview_path.clear();
            asset_preview_.material_albedo_preview_status.clear();
            asset_preview_.material_edit_status = "Cleared albedo texture";
            return;
        }
        const EditorMaterialAssetDraftActionDecision select_albedo_decision =
            DecideMaterialAssetDraftAction(
                EditorMaterialAssetDraftAction::SelectAlbedoTexture,
                asset_preview_.material_dirty);
        if (!select_albedo_decision.inline_message.empty()) {
            ui.Text(select_albedo_decision.inline_message);
        }
        ui.BeginDisabled(!select_albedo_decision.enabled);
        const bool select_albedo_clicked =
            ui.Button("Select Albedo Texture Asset") &&
            select_albedo_decision.enabled;
        if (!select_albedo_decision.enabled &&
            !select_albedo_decision.disabled_tooltip.empty()) {
            ui.SetItemTooltip(select_albedo_decision.disabled_tooltip);
        }
        ui.EndDisabled();
        if (select_albedo_clicked) {
            SelectAssetInBrowser(
                asset_preview_.material_albedo_texture_path);
            return;
        }
    }

    ui.Separator();
    ui.Text("Editable Properties");
    const std::vector<EditorMaterialAssetPropertyDescriptor>
        material_properties = DescribeEditorMaterialAssetProperties();
    for (const EditorMaterialAssetPropertyDescriptor& descriptor :
         material_properties) {
        const std::string type_name =
            EditorMaterialAssetPropertyTypeName(descriptor.type);
        if (descriptor.has_range) {
            ui.TextFormat("%s (%s): %s %.2f..%.2f",
                          descriptor.label.c_str(),
                          descriptor.storage_key.c_str(),
                          type_name.c_str(),
                          descriptor.min_value,
                          descriptor.max_value);
        } else {
            ui.TextFormat("%s (%s): %s",
                          descriptor.label.c_str(),
                          descriptor.storage_key.c_str(),
                          type_name.c_str());
        }
    }
    ui.Text(asset_preview_.material_dirty ? "Unsaved material changes" :
                                            "Material asset clean");
    if (!asset_preview_.material_edit_status.empty()) {
        ui.TextFormat("%s", asset_preview_.material_edit_status.c_str());
    }
    const EditorMaterialAssetDraftActionDecision save_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveChanges,
            asset_preview_.material_dirty);
    const EditorMaterialAssetDraftActionDecision save_reload_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveAndReloadReferences,
            asset_preview_.material_dirty);
    const EditorMaterialAssetDraftActionDecision save_apply_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveAndApplyToSelection,
            asset_preview_.material_dirty);
    const EditorMaterialAssetDraftActionDecision discard_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::DiscardChanges,
            asset_preview_.material_dirty);
    ui.BeginDisabled(!save_decision.enabled);
    const bool save_clicked =
        ui.Button("Save Material Changes") &&
        save_decision.enabled;
    if (!save_decision.enabled &&
        !save_decision.disabled_tooltip.empty()) {
        ui.SetItemTooltip(save_decision.disabled_tooltip);
    }
    const bool save_reload_clicked =
        ui.Button("Save and Reload Scene References") &&
        save_reload_decision.enabled;
    if (!save_reload_decision.enabled &&
        !save_reload_decision.disabled_tooltip.empty()) {
        ui.SetItemTooltip(save_reload_decision.disabled_tooltip);
    }
    const bool save_apply_clicked =
        ui.Button("Save and Apply to Selection") &&
        save_apply_decision.enabled;
    if (!save_apply_decision.enabled &&
        !save_apply_decision.disabled_tooltip.empty()) {
        ui.SetItemTooltip(save_apply_decision.disabled_tooltip);
    }
    const bool discard_clicked =
        ui.Button("Discard Material Changes") &&
        discard_decision.enabled;
    if (!discard_decision.enabled &&
        !discard_decision.disabled_tooltip.empty()) {
        ui.SetItemTooltip(discard_decision.disabled_tooltip);
    }
    ui.EndDisabled();

    if (save_clicked) {
        SaveSelectedMaterialAsset(asset);
        return;
    }
    if (save_reload_clicked) {
        const std::string material_asset_path = asset.relative_path;
        if (SaveSelectedMaterialAsset(asset)) {
            const auto asset_it = std::find_if(
                asset_database_.GetAssets().begin(),
                asset_database_.GetAssets().end(),
                [&material_asset_path](const EditorAssetRecord& candidate) {
                    return candidate.relative_path == material_asset_path &&
                           candidate.type == EditorAssetType::Material;
                });
            if (asset_it != asset_database_.GetAssets().end()) {
                ReloadMaterialAssetSceneReferences(*asset_it);
            } else {
                AddLog("Warn",
                       "Saved material is not in the current asset scan: " +
                           material_asset_path);
            }
        }
        return;
    }
    if (save_apply_clicked) {
        const std::string material_asset_path = asset.relative_path;
        if (SaveSelectedMaterialAsset(asset)) {
            const auto asset_it = std::find_if(
                asset_database_.GetAssets().begin(),
                asset_database_.GetAssets().end(),
                [&material_asset_path](const EditorAssetRecord& candidate) {
                    return candidate.relative_path == material_asset_path &&
                           candidate.type == EditorAssetType::Material;
                });
            if (asset_it != asset_database_.GetAssets().end()) {
                ApplyMaterialAssetToSelection(*asset_it);
            } else {
                AddLog("Warn",
                       "Saved material is not in the current asset scan: " +
                           material_asset_path);
            }
        }
        return;
    }
    if (discard_clicked) {
        ResetAssetPreview();
        return;
    }
    const EditorMaterialAssetDraftActionDecision reload_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ReloadSceneReferences,
            asset_preview_.material_dirty);
    if (!reload_decision.inline_message.empty()) {
        ui.Text(reload_decision.inline_message);
    }
    ui.BeginDisabled(!reload_decision.enabled);
    const bool reload_references_clicked =
        ui.Button("Reload Scene References") &&
        reload_decision.enabled;
    if (!reload_decision.enabled &&
        !reload_decision.disabled_tooltip.empty()) {
        ui.SetItemTooltip(reload_decision.disabled_tooltip);
    }
    ui.EndDisabled();
    if (reload_references_clicked) {
        ReloadMaterialAssetSceneReferences(asset);
        return;
    }
}

void EditorApp::DrawSelectedSceneAssetPreview(
    ToolUI& ui,
    const EditorAssetRecord& asset) {
    if (!EnsureSelectedSceneAssetPreview(asset)) {
        ui.TextFormat("%s", asset_preview_.status.c_str());
        return;
    }

    ui.TextFormat("Scene: %s", asset_preview_.scene_name.empty() ?
        asset.filename.c_str() : asset_preview_.scene_name.c_str());
    ui.TextFormat("%u entities (%u visible)",
                  asset_preview_.scene_entity_count,
                  asset_preview_.scene_visible_entity_count);
    ui.TextFormat("Components: %u mesh, %u camera, %u light",
                  asset_preview_.scene_mesh_count,
                  asset_preview_.scene_camera_count,
                  asset_preview_.scene_light_count);
    ui.TextFormat("Physics bodies: %u",
                  asset_preview_.scene_physics_body_count);
    if (asset_preview_.scene_active_camera_id.empty()) {
        ui.Text("Active Camera: none");
    } else {
        ui.TextFormat("Active Camera: %s",
                      asset_preview_.scene_active_camera_id.c_str());
    }
    if (asset_preview_.scene_environment_enabled) {
        ui.TextFormat("Environment: %s",
                      asset_preview_.scene_environment_path.empty() ?
                          "(enabled, no path)" :
                          asset_preview_.scene_environment_path.c_str());
    } else {
        ui.Text("Environment: disabled");
    }
    if (asset_preview_.scene_used_backup) {
        ui.Text("Preview recovered from scene backup");
    }
}

void EditorApp::DrawSelectedShaderAssetPreview(
    ToolUI& ui,
    const EditorAssetRecord& asset) {
    if (!EnsureSelectedShaderAssetPreview(asset)) {
        ui.TextFormat("%s", asset_preview_.status.c_str());
        return;
    }

    if (asset.type == EditorAssetType::Shader) {
        RenderAssetManager* assets = engine_.GetRenderAssets();
        const std::string identifier =
            GameResourceIdentifier(asset.relative_path);
        std::optional<ShaderReloadStatus> reload_status = assets ?
            assets->GetShaderReloadStatus(identifier) : std::nullopt;
        if (reload_status &&
            reload_status->version != asset_preview_.shader_version) {
            asset_preview_cache_.Invalidate(
                asset.relative_path, asset.type);
            ResetAssetPreview();
            if (!EnsureSelectedShaderAssetPreview(asset)) {
                ui.TextFormat("%s", asset_preview_.status.c_str());
                return;
            }
            reload_status = assets->GetShaderReloadStatus(identifier);
        }
        ui.TextFormat("Name: %s", asset_preview_.shader_name.c_str());
        ui.TextFormat("Version: %llu",
                      static_cast<unsigned long long>(
                          asset_preview_.shader_version));
        ui.TextFormat("Passes: %u", asset_preview_.shader_pass_count);
        ui.TextFormat("Properties: %u",
                      asset_preview_.shader_property_count);
        ui.TextFormat("Keywords: %u",
                      asset_preview_.shader_keyword_count);
        for (const std::string& pass : asset_preview_.shader_passes) {
            ui.TextFormat("  %s", pass.c_str());
        }

        if (reload_status) {
            ui.TextFormat("Reload: %s",
                          std::string(ShaderReloadStateName(
                              reload_status->state)).c_str());
            ui.TextFormat("Dependencies: %u",
                          static_cast<uint32_t>(
                              reload_status->dependencies.size()));
            for (const std::string& dependency :
                 reload_status->dependencies) {
                ui.TextFormat("  %s", dependency.c_str());
            }
            ui.TextFormat("Successful Reloads: %llu",
                          static_cast<unsigned long long>(
                              reload_status->reload_count));
            ui.TextFormat("Failed Reloads: %llu",
                          static_cast<unsigned long long>(
                              reload_status->failure_count));
            ui.TextFormat("Last Event: %s",
                          FormatReloadEventTime(
                              reload_status->last_event_time).c_str());
            if (!reload_status->last_error.empty()) {
                ui.TextFormat("Last Error: %s",
                              reload_status->last_error.c_str());
            }
        }
        if (assets && ui.Button("Reload Shader")) {
            const bool reloaded = assets->ReloadShader(identifier);
            AddLog(reloaded ? "Info" : "Error",
                   reloaded ? "Reloaded Shader: " + asset.relative_path :
                              "Shader reload failed: " +
                                  assets->GetLastShaderError());
            asset_preview_cache_.Invalidate(
                asset.relative_path, asset.type);
            ResetAssetPreview();
            ResetAssetValidation();
        }
        return;
    }

    ui.TextFormat("Entry: %s", asset_preview_.shader_entry_point.c_str());
    ui.TextFormat("Stage: %s", asset_preview_.shader_stage.c_str());
    ui.TextFormat("Push Constants: %u bytes",
                  asset_preview_.shader_push_constant_size);
    ui.TextFormat("Properties: %u",
                  asset_preview_.shader_property_count);
    ui.TextFormat("Textures: %u",
                  asset_preview_.shader_texture_count);
    ui.TextFormat("Descriptors: %u",
                  asset_preview_.shader_descriptor_count);
    if (!asset_preview_.shader_properties.empty()) {
        ui.Text("Properties");
        for (const EditorShaderPropertyPreview& property :
             asset_preview_.shader_properties) {
            ui.TextFormat("  %s: %s @%u (%u bytes)",
                          property.name.c_str(),
                          property.type.c_str(),
                          property.offset,
                          property.size);
        }
    }
    if (!asset_preview_.shader_textures.empty()) {
        ui.Text("Textures");
        for (const EditorShaderTexturePreview& texture :
             asset_preview_.shader_textures) {
            ui.TextFormat("  %s: set %u binding %u",
                          texture.name.c_str(),
                          texture.set,
                          texture.binding);
        }
    }
    if (!asset_preview_.shader_descriptors.empty()) {
        ui.Text("Descriptors");
        for (const EditorShaderDescriptorPreview& descriptor :
             asset_preview_.shader_descriptors) {
            ui.TextFormat("  %s: %s set %u binding %u count %u",
                          descriptor.name.c_str(),
                          descriptor.type.c_str(),
                          descriptor.set,
                          descriptor.binding,
                          descriptor.descriptor_count);
            if (descriptor.type == "CombinedImageSampler" &&
                !descriptor.texture_dimension.empty() &&
                descriptor.texture_dimension != "Unknown") {
                ui.TextFormat("    Dimension: %s",
                              descriptor.texture_dimension.c_str());
            }
        }
    }
}

void EditorApp::DrawSelectedAssetValidation(ToolUI& ui,
                                            const EditorAssetRecord& asset) {
    ui.Separator();
    ui.Text("Validation");

    const bool supported =
        asset.type == EditorAssetType::Texture ||
        asset.type == EditorAssetType::GLTF ||
        asset.type == EditorAssetType::Environment ||
        asset.type == EditorAssetType::Material ||
        asset.type == EditorAssetType::Scene ||
        asset.type == EditorAssetType::Shader ||
        asset.type == EditorAssetType::ShaderSource;
    if (!supported) {
        ui.Text("Validation is not available for this asset type");
        return;
    }

    const bool material_dirty =
        asset.type == EditorAssetType::Material &&
        asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == EditorAssetType::Material &&
        asset_preview_.material_dirty;
    bool saved_and_validated = false;
    if (material_dirty) {
        const EditorMaterialAssetDraftActionDecision validate_decision =
            DecideMaterialAssetDraftAction(
                EditorMaterialAssetDraftAction::ValidateAsset,
                material_dirty);
        if (ui.Button("Save and Validate Material")) {
            const std::string material_asset_path = asset.relative_path;
            if (SaveSelectedMaterialAsset(asset)) {
                const auto asset_it = std::find_if(
                    asset_database_.GetAssets().begin(),
                    asset_database_.GetAssets().end(),
                    [&material_asset_path](
                        const EditorAssetRecord& candidate) {
                        return candidate.relative_path ==
                                   material_asset_path &&
                               candidate.type == EditorAssetType::Material;
                    });
                if (asset_it != asset_database_.GetAssets().end()) {
                    ValidateSelectedAsset(*asset_it);
                    saved_and_validated = true;
                } else {
                    AddLog("Warn",
                           "Saved material is not in the current asset scan: " +
                               material_asset_path);
                }
            }
        }
        if (!saved_and_validated) {
            ui.Text(validate_decision.inline_message);
            return;
        }
    } else if (ui.Button("Validate Asset")) {
        ValidateSelectedAsset(asset);
    }

    if (!asset_validation_.attempted ||
        asset_validation_.relative_path != asset.relative_path ||
        asset_validation_.type != asset.type) {
        ui.Text("Not validated yet");
        return;
    }

    ui.TextFormat("%s: %s",
                  asset_validation_.success ? "Valid" : "Invalid",
                  asset_validation_.status.c_str());
    if (!asset_validation_.detail.empty()) {
        ui.TextFormat("Detail: %s", asset_validation_.detail.c_str());
    }
    if (asset.type == EditorAssetType::Environment) {
        const EditorAssetImportSettingsEntry import_settings =
            asset_import_settings_.GetEffectiveSettings(asset);
        ui.TextFormat("Validation bake size: %u",
                      import_settings.environment_cube_face_size);
    }
}

void EditorApp::ResetAssetPreview() {
    asset_preview_ = {};
}

bool EditorApp::RestoreAssetPreviewFromCache(
    const EditorAssetRecord& asset,
    bool* success) {
    const EditorAssetPreviewCacheEntry* cached =
        asset_preview_cache_.Find(asset);
    if (!cached) {
        return false;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = cached->relative_path;
    asset_preview_.type = cached->type;
    asset_preview_.texture = cached->texture;
    asset_preview_.width = cached->width;
    asset_preview_.height = cached->height;
    asset_preview_.mesh_count = cached->mesh_count;
    asset_preview_.mesh_instance_count = cached->mesh_instance_count;
    asset_preview_.material_count = cached->material_count;
    asset_preview_.texture_count = cached->texture_count;
    asset_preview_.node_count = cached->node_count;
    asset_preview_.animation_count = cached->animation_count;
    asset_preview_.has_bounds = cached->has_bounds;
    asset_preview_.bounds_min = cached->bounds_min;
    asset_preview_.bounds_max = cached->bounds_max;
    asset_preview_.material_name = cached->material_name;
    asset_preview_.material_base_color = cached->material_base_color;
    asset_preview_.material_roughness = cached->material_roughness;
    asset_preview_.material_metallic = cached->material_metallic;
    asset_preview_.material_albedo_texture_path =
        cached->material_albedo_texture_path;
    asset_preview_.scene_name = cached->scene_name;
    asset_preview_.scene_active_camera_id = cached->scene_active_camera_id;
    asset_preview_.scene_environment_path = cached->scene_environment_path;
    asset_preview_.scene_entity_count = cached->scene_entity_count;
    asset_preview_.scene_visible_entity_count =
        cached->scene_visible_entity_count;
    asset_preview_.scene_mesh_count = cached->scene_mesh_count;
    asset_preview_.scene_camera_count = cached->scene_camera_count;
    asset_preview_.scene_light_count = cached->scene_light_count;
    asset_preview_.scene_physics_body_count =
        cached->scene_physics_body_count;
    asset_preview_.scene_environment_enabled =
        cached->scene_environment_enabled;
    asset_preview_.scene_used_backup = cached->scene_used_backup;
    asset_preview_.shader_entry_point = cached->shader_entry_point;
    asset_preview_.shader_stage = cached->shader_stage;
    asset_preview_.shader_push_constant_size =
        cached->shader_push_constant_size;
    asset_preview_.shader_property_count = cached->shader_property_count;
    asset_preview_.shader_texture_count = cached->shader_texture_count;
    asset_preview_.shader_descriptor_count = cached->shader_descriptor_count;
    asset_preview_.shader_properties = cached->shader_properties;
    asset_preview_.shader_textures = cached->shader_textures;
    asset_preview_.shader_descriptors = cached->shader_descriptors;
    asset_preview_.attempted = true;
    asset_preview_.status = cached->status;
    if (success) {
        *success = cached->success;
    }
    return true;
}

void EditorApp::StoreAssetPreviewInCache(
    const EditorAssetRecord& asset,
    bool success) {
    EditorAssetPreviewCacheEntry entry;
    entry.success = success;
    entry.status = asset_preview_.status;
    entry.texture = asset_preview_.texture;
    entry.width = asset_preview_.width;
    entry.height = asset_preview_.height;
    entry.mesh_count = asset_preview_.mesh_count;
    entry.mesh_instance_count = asset_preview_.mesh_instance_count;
    entry.material_count = asset_preview_.material_count;
    entry.texture_count = asset_preview_.texture_count;
    entry.node_count = asset_preview_.node_count;
    entry.animation_count = asset_preview_.animation_count;
    entry.has_bounds = asset_preview_.has_bounds;
    entry.bounds_min = asset_preview_.bounds_min;
    entry.bounds_max = asset_preview_.bounds_max;
    entry.material_name = asset_preview_.material_name;
    entry.material_base_color = asset_preview_.material_base_color;
    entry.material_roughness = asset_preview_.material_roughness;
    entry.material_metallic = asset_preview_.material_metallic;
    entry.material_albedo_texture_path =
        asset_preview_.material_albedo_texture_path;
    entry.scene_name = asset_preview_.scene_name;
    entry.scene_active_camera_id = asset_preview_.scene_active_camera_id;
    entry.scene_environment_path = asset_preview_.scene_environment_path;
    entry.scene_entity_count = asset_preview_.scene_entity_count;
    entry.scene_visible_entity_count = asset_preview_.scene_visible_entity_count;
    entry.scene_mesh_count = asset_preview_.scene_mesh_count;
    entry.scene_camera_count = asset_preview_.scene_camera_count;
    entry.scene_light_count = asset_preview_.scene_light_count;
    entry.scene_physics_body_count =
        asset_preview_.scene_physics_body_count;
    entry.scene_environment_enabled =
        asset_preview_.scene_environment_enabled;
    entry.scene_used_backup = asset_preview_.scene_used_backup;
    entry.shader_entry_point = asset_preview_.shader_entry_point;
    entry.shader_stage = asset_preview_.shader_stage;
    entry.shader_push_constant_size =
        asset_preview_.shader_push_constant_size;
    entry.shader_property_count = asset_preview_.shader_property_count;
    entry.shader_texture_count = asset_preview_.shader_texture_count;
    entry.shader_descriptor_count = asset_preview_.shader_descriptor_count;
    entry.shader_properties = asset_preview_.shader_properties;
    entry.shader_textures = asset_preview_.shader_textures;
    entry.shader_descriptors = asset_preview_.shader_descriptors;
    asset_preview_cache_.Store(asset, std::move(entry));
}

void EditorApp::ResetAssetValidation() {
    asset_validation_ = {};
}

bool EditorApp::HasDirtyMaterialAssetPreview() const {
    return asset_preview_.attempted &&
        asset_preview_.type == EditorAssetType::Material &&
        asset_preview_.material_dirty;
}

bool EditorApp::BlockDirtyMaterialAssetPreview(
    std::string_view action, bool show_project_panel) {
    if (!HasDirtyMaterialAssetPreview()) {
        return false;
    }

    const std::string message =
        BuildMaterialAssetDirtyDraftMessage(action);
    asset_preview_.material_edit_status = message;
    AddLog("Info", message);
    SetProjectStatus("Warn", message);
    show_asset_browser_ = true;
    if (show_project_panel) {
        show_project_panel_ = true;
    }
    return true;
}

bool EditorApp::TrySelectAssetInBrowser(std::string_view relative_path,
                                        std::string_view action) {
    const std::string normalized =
        NormalizeAssetReferenceString(relative_path);
    if (normalized.empty()) {
        return false;
    }
    if (selected_asset_path_ == normalized) {
        return true;
    }
    if (HasDirtyMaterialAssetPreview()) {
        const std::string message =
            BuildMaterialAssetDirtyDraftMessage(action);
        asset_preview_.material_edit_status = message;
        AddLog("Info", message);
        return false;
    }

    selected_asset_path_ = normalized;
    ResetAssetPreview();
    ResetAssetValidation();
    return true;
}

bool EditorApp::EnsureSelectedImageAssetPreview(
    const EditorAssetRecord& asset) {
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type) {
        return asset_preview_.texture != INVALID_TEXTURE;
    }
    bool cached_success = false;
    if (RestoreAssetPreviewFromCache(asset, &cached_success)) {
        return cached_success;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = asset.relative_path;
    asset_preview_.type = asset.type;
    asset_preview_.attempted = true;

    RenderAssetManager* render_assets = engine_.GetRenderAssets();
    if (!render_assets) {
        asset_preview_.status = "Preview unavailable: no render assets";
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    const EditorAssetImportSettingsEntry import_settings =
        asset_import_settings_.GetEffectiveSettings(asset);
    const TextureHandle texture =
        render_assets->LoadTexture(GameResourceIdentifier(asset.relative_path),
                                   import_settings.texture_srgb);
    if (texture == INVALID_TEXTURE) {
        asset_preview_.status = "Preview failed to load source image";
        if (ResourceManager* resources = render_assets->GetResourceManager()) {
            const std::string detail =
                BuildAssetLoaderFailureDetail(*resources,
                                              asset.relative_path);
            if (!detail.empty()) {
                asset_preview_.status += ": " + detail;
            }
        }
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    asset_preview_.texture = texture;
    asset_preview_.status =
        std::string("Ready (") +
        TextureColorSpaceLabel(import_settings.texture_srgb) + ")";

    if (IRenderer* renderer = render_assets->GetRenderer()) {
        TextureInfo info;
        if (renderer->GetTextureInfo(texture, &info)) {
            asset_preview_.width = info.width;
            asset_preview_.height = info.height;
        }
    }
    StoreAssetPreviewInCache(asset, true);
    return true;
}

bool EditorApp::EnsureSelectedGLTFAssetPreview(
    const EditorAssetRecord& asset) {
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type) {
        return asset_preview_.status == "Ready";
    }
    bool cached_success = false;
    if (RestoreAssetPreviewFromCache(asset, &cached_success)) {
        return cached_success;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = asset.relative_path;
    asset_preview_.type = asset.type;
    asset_preview_.attempted = true;

    ResourceManager* resources = engine_.GetResourceManager();
    if (!resources) {
        asset_preview_.status = "Preview unavailable: no ResourceManager";
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    const GLTFModelResourceHandle model_handle =
        resources->LoadGLTF(GameResourceIdentifier(asset.relative_path));
    const GLTFModel* model = resources->GetGLTFModel(model_handle);
    if (!model) {
        asset_preview_.status = "glTF preview failed to load";
        const std::string detail =
            BuildAssetLoaderFailureDetail(*resources, asset.relative_path);
        if (!detail.empty()) {
            asset_preview_.status += ": " + detail;
        }
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    asset_preview_.mesh_count =
        static_cast<uint32_t>(model->GetMeshes().size());
    asset_preview_.mesh_instance_count =
        static_cast<uint32_t>(model->GetMeshInstances().size());
    asset_preview_.material_count =
        static_cast<uint32_t>(model->GetMaterials().size());
    asset_preview_.texture_count =
        static_cast<uint32_t>(model->GetTextures().size());
    asset_preview_.node_count =
        static_cast<uint32_t>(model->GetNodes().size());
    asset_preview_.animation_count =
        static_cast<uint32_t>(model->GetAnimations().size());
    if (model->HasBounds()) {
        const ResourceBounds& bounds = model->GetBounds();
        asset_preview_.has_bounds = true;
        asset_preview_.bounds_min = bounds.min;
        asset_preview_.bounds_max = bounds.max;
    }
    asset_preview_.status = "Ready";
    StoreAssetPreviewInCache(asset, true);
    return true;
}

bool EditorApp::EnsureSelectedMaterialAssetPreview(
    const EditorAssetRecord& asset) {
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type) {
        return asset_preview_.status == "Ready";
    }
    bool cached_success = false;
    if (RestoreAssetPreviewFromCache(asset, &cached_success)) {
        return cached_success;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = asset.relative_path;
    asset_preview_.type = asset.type;
    asset_preview_.attempted = true;

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetLoadResult result =
        serializer.Load(asset.absolute_path);
    if (!result.success) {
        asset_preview_.status = "Material preview failed to load";
        if (!result.error.empty()) {
            asset_preview_.status += ": " + result.error;
        }
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    asset_preview_.material_name = result.material.name;
    asset_preview_.material_base_color = result.material.base_color;
    asset_preview_.material_roughness = result.material.roughness;
    asset_preview_.material_metallic = result.material.metallic;
    asset_preview_.material_albedo_texture_path =
        result.material.albedo_texture_path;
    asset_preview_.status = "Ready";
    StoreAssetPreviewInCache(asset, true);
    return true;
}

bool EditorApp::EnsureSelectedSceneAssetPreview(
    const EditorAssetRecord& asset) {
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type) {
        return asset_preview_.status == "Ready";
    }
    bool cached_success = false;
    if (RestoreAssetPreviewFromCache(asset, &cached_success)) {
        return cached_success;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = asset.relative_path;
    asset_preview_.type = asset.type;
    asset_preview_.attempted = true;

    const SceneLoadResult result = scene_serializer_.Load(asset.absolute_path);
    if (!result.success) {
        asset_preview_.status = "Scene preview failed to load";
        if (!result.error.empty()) {
            asset_preview_.status += ": " + result.error;
        }
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    const EditorDocument& scene_document = result.document;
    asset_preview_.scene_name = scene_document.GetName();
    asset_preview_.scene_active_camera_id =
        scene_document.GetActiveCameraId();
    const EditorEnvironmentData& environment =
        scene_document.GetEnvironment();
    asset_preview_.scene_environment_enabled = environment.enabled;
    asset_preview_.scene_environment_path = environment.path;
    asset_preview_.scene_used_backup = result.used_backup;

    for (const EditorEntity& entity : scene_document.GetEntities()) {
        ++asset_preview_.scene_entity_count;
        if (entity.visible) {
            ++asset_preview_.scene_visible_entity_count;
        }
        if (entity.has_mesh) {
            ++asset_preview_.scene_mesh_count;
        }
        if (entity.has_camera) {
            ++asset_preview_.scene_camera_count;
        }
        if (entity.has_light) {
            ++asset_preview_.scene_light_count;
        }
        if (entity.has_physics_body) {
            ++asset_preview_.scene_physics_body_count;
        }
    }

    asset_preview_.status = "Ready";
    StoreAssetPreviewInCache(asset, true);
    return true;
}

bool EditorApp::EnsureSelectedShaderAssetPreview(
    const EditorAssetRecord& asset) {
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type) {
        return asset_preview_.status == "Ready";
    }
    bool cached_success = false;
    if (RestoreAssetPreviewFromCache(asset, &cached_success)) {
        return cached_success;
    }

    ResetAssetPreview();
    asset_preview_.relative_path = asset.relative_path;
    asset_preview_.type = asset.type;
    asset_preview_.attempted = true;
    asset_preview_.shader_entry_point = "main";

    if (asset.type == EditorAssetType::Shader) {
        RenderAssetManager* assets = engine_.GetRenderAssets();
        if (!assets) {
            asset_preview_.status =
                "Shader preview unavailable: no render asset manager";
            StoreAssetPreviewInCache(asset, false);
            return false;
        }
        const ShaderHandle shader = assets->LoadShader(
            GameResourceIdentifier(asset.relative_path));
        if (shader == INVALID_SHADER) {
            asset_preview_.status = "Shader load failed: " +
                assets->GetLastShaderError();
            StoreAssetPreviewInCache(asset, false);
            return false;
        }
        IRenderer* renderer = engine_.GetRenderer();
        const ShaderDesc* desc = renderer ?
            renderer->GetShaderDesc(shader) : nullptr;
        if (!desc) {
            asset_preview_.status =
                "Shader preview failed: renderer metadata unavailable";
            StoreAssetPreviewInCache(asset, false);
            return false;
        }
        asset_preview_.shader_name = desc->name;
        asset_preview_.shader_version = renderer->GetShaderVersion(shader);
        asset_preview_.shader_pass_count =
            static_cast<uint32_t>(desc->passes.size());
        asset_preview_.shader_keyword_count =
            static_cast<uint32_t>(desc->keywords.size());
        asset_preview_.shader_property_count =
            static_cast<uint32_t>(desc->properties.size());
        for (const ShaderPassDesc& pass : desc->passes) {
            asset_preview_.shader_passes.push_back(
                pass.name + " (" +
                std::string(ShaderPassTypeName(pass.type)) + ")");
        }
        asset_preview_.status = "Ready";
        StoreAssetPreviewInCache(asset, true);
        return true;
    }

    IRenderer* renderer = engine_.GetRenderer();
    if (!renderer) {
        asset_preview_.status = "Shader preview unavailable: no renderer";
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    ShaderLayout layout;
    RHIShaderStage stage = RHIShaderStage::Vertex;
    if (!renderer->ReflectShaderModuleLayout(
            GameResourceIdentifier(asset.relative_path), "main", &layout,
            &stage)) {
        asset_preview_.status = "Shader preview failed: " +
            BuildShaderReflectionFailureDetail(asset, "main");
        StoreAssetPreviewInCache(asset, false);
        return false;
    }

    FillShaderPreviewFields(&asset_preview_, layout, stage, "main");
    asset_preview_.status = "Ready";
    StoreAssetPreviewInCache(asset, true);
    return true;
}

bool EditorApp::EnsureMaterialAlbedoTexturePreview() {
    const std::string albedo_path =
        NormalizeAssetReferenceString(
            asset_preview_.material_albedo_texture_path);
    if (albedo_path.empty()) {
        asset_preview_.texture = INVALID_TEXTURE;
        asset_preview_.width = 0;
        asset_preview_.height = 0;
        asset_preview_.material_albedo_preview_path.clear();
        asset_preview_.material_albedo_preview_status.clear();
        return false;
    }

    if (asset_preview_.material_albedo_preview_path == albedo_path &&
        !asset_preview_.material_albedo_preview_status.empty()) {
        return asset_preview_.texture != INVALID_TEXTURE;
    }

    asset_preview_.texture = INVALID_TEXTURE;
    asset_preview_.width = 0;
    asset_preview_.height = 0;
    asset_preview_.material_albedo_preview_path = albedo_path;
    asset_preview_.material_albedo_preview_status.clear();

    const EditorAssetRecord* albedo_asset = nullptr;
    const auto albedo_it = std::find_if(
        asset_database_.GetAssets().begin(),
        asset_database_.GetAssets().end(),
        [&albedo_path](const EditorAssetRecord& candidate) {
            return candidate.relative_path == albedo_path &&
                   candidate.type == EditorAssetType::Texture;
        });
    if (albedo_it != asset_database_.GetAssets().end()) {
        albedo_asset = &(*albedo_it);
        if (const EditorAssetPreviewCacheEntry* cached =
                asset_preview_cache_.Find(*albedo_asset)) {
            asset_preview_.texture = cached->texture;
            asset_preview_.width = cached->width;
            asset_preview_.height = cached->height;
            asset_preview_.material_albedo_preview_status = cached->status;
            return cached->success && cached->texture != INVALID_TEXTURE;
        }
    }

    auto store_albedo_preview = [this, albedo_asset](bool success) {
        if (!albedo_asset) {
            return;
        }
        EditorAssetPreviewCacheEntry entry;
        entry.success = success;
        entry.status = asset_preview_.material_albedo_preview_status;
        entry.texture = asset_preview_.texture;
        entry.width = asset_preview_.width;
        entry.height = asset_preview_.height;
        asset_preview_cache_.Store(*albedo_asset, std::move(entry));
    };

    RenderAssetManager* render_assets = engine_.GetRenderAssets();
    if (!render_assets) {
        asset_preview_.material_albedo_preview_status =
            "Albedo preview unavailable: no render assets";
        store_albedo_preview(false);
        return false;
    }

    bool albedo_srgb = true;
    if (albedo_asset) {
        albedo_srgb =
            asset_import_settings_
                .GetEffectiveSettings(*albedo_asset)
                .texture_srgb;
    }
    const std::string albedo_identifier =
        GameResourceIdentifier(albedo_path);
    const TextureHandle texture =
        render_assets->LoadTexture(albedo_identifier, albedo_srgb);
    if (texture == INVALID_TEXTURE) {
        asset_preview_.material_albedo_preview_status =
            "Albedo preview failed to load";
        if (ResourceManager* resources = render_assets->GetResourceManager()) {
            const std::string detail =
                BuildAssetLoaderFailureDetail(*resources, albedo_identifier);
            if (!detail.empty()) {
                asset_preview_.material_albedo_preview_status +=
                    ": " + detail;
            }
        }
        store_albedo_preview(false);
        return false;
    }

    asset_preview_.texture = texture;
    asset_preview_.material_albedo_preview_status = "Ready";
    if (IRenderer* renderer = render_assets->GetRenderer()) {
        TextureInfo info;
        if (renderer->GetTextureInfo(texture, &info)) {
            asset_preview_.width = info.width;
            asset_preview_.height = info.height;
        }
    }
    store_albedo_preview(true);
    return true;
}

void EditorApp::ValidateSelectedAsset(const EditorAssetRecord& asset) {
    ResetAssetValidation();
    asset_validation_.relative_path = asset.relative_path;
    asset_validation_.type = asset.type;
    asset_validation_.attempted = true;

    ResourceManager* resources = engine_.GetResourceManager();
    const EditorAssetImportSettingsEntry import_settings =
        asset_import_settings_.GetEffectiveSettings(asset);

    auto set_loader_failure =
        [this, resources](std::string status,
                          std::string_view requested_path) {
        asset_validation_.status = std::move(status);
        if (!resources) {
            asset_validation_.detail = "No ResourceManager is available";
            return;
        }
        const std::string detail =
            BuildAssetLoaderFailureDetail(*resources, requested_path);
        asset_validation_.detail =
            detail.empty() ? "No loader detail reported" : detail;
    };

    switch (asset.type) {
        case EditorAssetType::Texture: {
            if (!resources) {
                set_loader_failure("Texture loader unavailable",
                                   asset.relative_path);
                return;
            }
            const TextureResourceHandle texture_handle =
                resources->LoadTexture(
                    GameResourceIdentifier(asset.relative_path),
                                       import_settings.texture_srgb);
            const Texture* texture =
                resources->GetTexture(texture_handle);
            if (!texture) {
                set_loader_failure("Texture loader failed",
                                   asset.relative_path);
                return;
            }

            const Texture::Info& info = texture->GetInfo();
            asset_validation_.success = true;
            asset_validation_.status = "Texture loaded";
            std::ostringstream detail;
            detail << info.width << "x" << info.height << ", "
                   << info.channels << " channels"
                   << ", import settings: "
                   << TextureColorSpaceLabel(import_settings.texture_srgb)
                   << ", generate mipmaps "
                   << EnabledLabel(
                          import_settings.texture_generate_mipmaps);
            asset_validation_.detail = detail.str();
            return;
        }
        case EditorAssetType::GLTF: {
            if (!resources) {
                set_loader_failure("glTF loader unavailable",
                                   asset.relative_path);
                return;
            }
            const GLTFModelResourceHandle model_handle =
                resources->LoadGLTF(
                    GameResourceIdentifier(asset.relative_path));
            const GLTFModel* model =
                resources->GetGLTFModel(model_handle);
            if (!model) {
                set_loader_failure("glTF loader failed",
                                   asset.relative_path);
                return;
            }

            asset_validation_.success = true;
            asset_validation_.status = "glTF loaded";
            std::ostringstream detail;
            detail << model->GetMeshes().size() << " meshes, "
                   << model->GetMeshInstances().size() << " mesh instances, "
                   << model->GetMaterials().size() << " materials, "
                   << model->GetTextures().size() << " textures, "
                   << model->GetNodes().size() << " nodes, "
                   << model->GetAnimations().size() << " animations"
                   << "; import settings: scale "
                   << import_settings.gltf_scale
                   << ", materials "
                   << EnabledLabel(import_settings.gltf_import_materials)
                   << ", animations "
                   << EnabledLabel(import_settings.gltf_import_animations)
                   << ", colliders "
                   << EnabledLabel(import_settings.gltf_generate_colliders);
            asset_validation_.detail = detail.str();
            return;
        }
        case EditorAssetType::Environment: {
            if (!resources) {
                set_loader_failure("Environment loader unavailable",
                                   asset.relative_path);
                return;
            }
            const EnvironmentMapResourceHandle environment_handle =
                resources->LoadEnvironmentMap(
                    asset.relative_path,
                    import_settings.environment_cube_face_size);
            const EnvironmentMap* environment =
                resources->GetEnvironmentMap(environment_handle);
            if (!environment || !environment->IsLoaded()) {
                set_loader_failure("Environment loader failed",
                                   asset.relative_path);
                return;
            }

            asset_validation_.success = true;
            asset_validation_.status = "Environment loaded and baked";
            std::ostringstream detail;
            detail << "cube face size "
                   << import_settings.environment_cube_face_size;
            const Texture* skybox = environment->GetSkybox();
            const Texture* irradiance = environment->GetIrradiance();
            const Texture* prefiltered = environment->GetPrefiltered();
            const Texture* brdf_lut = environment->GetBRDFLUT();
            if (skybox) {
                detail << "; skybox " << skybox->GetInfo().width << "x"
                       << skybox->GetInfo().height;
            }
            if (irradiance) {
                detail << ", irradiance "
                       << irradiance->GetInfo().width << "x"
                       << irradiance->GetInfo().height;
            }
            if (prefiltered) {
                detail << ", prefiltered "
                       << prefiltered->GetInfo().width << "x"
                       << prefiltered->GetInfo().height;
            }
            if (brdf_lut) {
                detail << ", BRDF LUT " << brdf_lut->GetInfo().width << "x"
                       << brdf_lut->GetInfo().height;
            }
            asset_validation_.detail = detail.str();
            return;
        }
        case EditorAssetType::Material: {
            EditorMaterialAssetSerializer serializer;
            const EditorMaterialAssetLoadResult result =
                serializer.Load(asset.absolute_path);
            if (!result.success) {
                asset_validation_.status = "Material loader failed";
                asset_validation_.detail =
                    result.error.empty() ? "No loader detail reported" :
                                           result.error;
                return;
            }

            std::ostringstream detail;
            detail << "base color "
                   << result.material.base_color.x << ", "
                   << result.material.base_color.y << ", "
                   << result.material.base_color.z << ", "
                   << result.material.base_color.w
                   << ", roughness " << result.material.roughness
                   << ", metallic " << result.material.metallic;
            if (!result.material.albedo_texture_path.empty()) {
                const std::string albedo_path =
                    NormalizeAssetReferenceString(
                        result.material.albedo_texture_path);
                detail << ", albedo " << albedo_path;
                if (!resources) {
                    asset_validation_.status =
                        "Material albedo loader unavailable";
                    asset_validation_.detail =
                        detail.str() + "; no ResourceManager is available";
                    return;
                }

                bool albedo_srgb = true;
                const auto albedo_asset_it = std::find_if(
                    asset_database_.GetAssets().begin(),
                    asset_database_.GetAssets().end(),
                    [&albedo_path](const EditorAssetRecord& candidate) {
                        return candidate.relative_path == albedo_path &&
                               candidate.type == EditorAssetType::Texture;
                    });
                if (albedo_asset_it != asset_database_.GetAssets().end()) {
                    albedo_srgb =
                        asset_import_settings_
                            .GetEffectiveSettings(*albedo_asset_it)
                            .texture_srgb;
                }

                const TextureResourceHandle albedo_handle =
                    resources->LoadTexture(
                        GameResourceIdentifier(albedo_path), albedo_srgb);
                const Texture* albedo =
                    resources->GetTexture(albedo_handle);
                if (!albedo) {
                    asset_validation_.status =
                        "Material albedo loader failed";
                    const std::string loader_detail =
                        BuildAssetLoaderFailureDetail(
                            *resources, GameResourceIdentifier(albedo_path));
                    asset_validation_.detail =
                        detail.str() + "; " +
                        (loader_detail.empty() ?
                             "No loader detail reported" : loader_detail);
                    return;
                }

                const Texture::Info& info = albedo->GetInfo();
                detail << " " << info.width << "x" << info.height
                       << ", " << info.channels << " channels"
                       << ", "
                       << TextureColorSpaceLabel(albedo_srgb);
            }

            asset_validation_.success = true;
            asset_validation_.status = "Material loaded";
            asset_validation_.detail = detail.str();
            return;
        }
        case EditorAssetType::Scene: {
            const SceneLoadResult result =
                scene_serializer_.Load(asset.absolute_path);
            if (!result.success) {
                asset_validation_.status = "Scene loader failed";
                asset_validation_.detail = result.error;
                return;
            }

            asset_validation_.success = true;
            asset_validation_.status = "Scene loaded";
            std::ostringstream detail;
            detail << result.document.GetEntities().size() << " entities";
            if (!result.document.GetActiveCameraId().empty()) {
                detail << ", active camera "
                       << result.document.GetActiveCameraId();
            }
            const EditorEnvironmentData& environment =
                result.document.GetEnvironment();
            detail << ", environment "
                   << (environment.enabled ? "enabled" : "disabled");
            if (result.used_backup) {
                detail << ", recovered from backup";
            }
            asset_validation_.detail = detail.str();
            return;
        }
        case EditorAssetType::Shader:
        case EditorAssetType::ShaderSource: {
            if (asset.type == EditorAssetType::Shader) {
                RenderAssetManager* assets = engine_.GetRenderAssets();
                const ShaderHandle shader = assets ? assets->LoadShader(
                    GameResourceIdentifier(asset.relative_path)) :
                    INVALID_SHADER;
                IRenderer* renderer = engine_.GetRenderer();
                const ShaderDesc* desc =
                    renderer && shader != INVALID_SHADER ?
                        renderer->GetShaderDesc(shader) : nullptr;
                if (!desc) {
                    asset_validation_.status = "Shader validation failed";
                    asset_validation_.detail = assets ?
                        assets->GetLastShaderError() :
                        "No render asset manager is available";
                    return;
                }
                asset_validation_.success = true;
                asset_validation_.status = "Shader validated";
                asset_validation_.detail =
                    std::to_string(desc->passes.size()) + " passes, " +
                    std::to_string(desc->properties.size()) +
                    " properties, version " +
                    std::to_string(renderer->GetShaderVersion(shader));
                return;
            }
            IRenderer* renderer = engine_.GetRenderer();
            if (!renderer) {
                asset_validation_.status = "Shader reflector unavailable";
                asset_validation_.detail = "No renderer is available";
                return;
            }

            ShaderLayout layout;
            RHIShaderStage stage = RHIShaderStage::Vertex;
            if (!renderer->ReflectShaderModuleLayout(
                    GameResourceIdentifier(asset.relative_path), "main",
                    &layout, &stage)) {
                asset_validation_.status = "Shader reflection failed";
                asset_validation_.detail =
                    BuildShaderReflectionFailureDetail(asset, "main");
                return;
            }

            EditorAssetPreviewCacheEntry summary;
            FillShaderPreviewFields(&summary, layout, stage, "main");
            asset_validation_.success = true;
            asset_validation_.status = "Shader reflected";
            asset_validation_.detail = BuildShaderLayoutSummary(summary);
            return;
        }
        default:
            asset_validation_.status =
                "Validation is not available for this asset type";
            return;
    }
}

void EditorApp::DrawAssetDirectoryTree(
    ToolUI& ui, std::string_view parent) {
    for (const std::string& directory : asset_database_.GetDirectories()) {
        if (!IsDirectChildDirectory(directory, parent)) {
            continue;
        }

        const bool selected = selected_asset_directory_ == directory;
        const std::string label =
            DirectoryBaseName(directory) + (selected ? " *" : "");
        if (ui.TreeNode(label, selected)) {
            if (ui.Selectable("Use this folder", selected)) {
                selected_asset_directory_ = directory;
            }
            DrawAssetDirectoryTree(ui, directory);
            ui.TreePop();
        }
    }
}

void EditorApp::DrawConsolePanel(ToolUI& ui) {
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(
        std::max(384.0f, ui.GetDisplayWidth() - 652.0f),
        std::max(476.0f, display_height - 214.0f));
    ui.SetNextWindowSize(320.0f, 200.0f);
    if (ui.BeginWindow("Console")) {
        ui.InputText("Search", &console_search_text_);
        ui.SameLine();
        if (ui.Button("Clear")) {
            log_entries_.Clear();
        }

        ui.Checkbox("Info", &console_show_info_);
        ui.SameLine();
        ui.Checkbox("Warn", &console_show_warn_);
        ui.SameLine();
        ui.Checkbox("Error", &console_show_error_);

        const EditorLogFilter filter{
            .search_text = console_search_text_,
            .show_info = console_show_info_,
            .show_warn = console_show_warn_,
            .show_error = console_show_error_,
        };
        const std::vector<const EditorLogEntry*> filtered_entries =
            FilterEditorLogEntries(log_entries_.Entries(), filter);
        ui.TextFormat("Showing: %llu/%llu",
                      static_cast<unsigned long long>(
                          filtered_entries.size()),
                      static_cast<unsigned long long>(
                          log_entries_.Entries().size()));
        if (ui.BeginChild("console_log_entries", 0.0f, 92.0f)) {
            for (const EditorLogEntry* entry : filtered_entries) {
                if (!entry) {
                    continue;
                }
                ui.TextFormat("[%s] %s", entry->level.c_str(),
                              entry->message.c_str());
            }
        }
        ui.EndChild();
        if (filtered_entries.empty() && !log_entries_.Entries().empty()) {
            ui.Text("No console entries match the current filter");
        } else if (log_entries_.Entries().empty()) {
            ui.Text("Console is empty");
        }
        ui.TextFormat("Stored: %llu max",
                      static_cast<unsigned long long>(
                          log_entries_.MaxEntries()));
    }
    ui.EndWindow();
}

void EditorApp::DrawPerformancePanel(ToolUI& ui) {
    const float display_width = std::max(1.0f, ui.GetDisplayWidth());
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(std::max(624.0f, display_width - 332.0f),
                             std::max(476.0f, display_height - 274.0f));
    ui.SetNextWindowSize(320.0f, 260.0f);
    if (ui.BeginWindow("Performance")) {
        if (PerformanceStats* stats = engine_.GetPerformanceStats()) {
            const PerformanceSnapshot& snapshot = stats->GetSnapshot();
            ui.TextFormat("RHI: %s", snapshot.rhi_backend_name.c_str());
            ui.TextFormat("FPS: %.1f", snapshot.fps);
            ui.TextFormat("Frame: %.2f ms", snapshot.frame_time_ms);
            ui.TextFormat("CPU: %.2f ms", snapshot.cpu_frame_time_ms);
            ui.Separator();
            ui.TextFormat("Scene draws: %llu",
                          static_cast<unsigned long long>(
                              snapshot.scene_draw_calls));
            ui.TextFormat("Scene tris: %llu",
                          static_cast<unsigned long long>(
                              snapshot.scene_triangles));
            ui.TextFormat("UI draws: %llu",
                          static_cast<unsigned long long>(
                              snapshot.ui_draw_calls));
        }
        size_t visible_entities = 0;
        size_t mesh_components = 0;
        size_t camera_components = 0;
        size_t light_components = 0;
        size_t physics_components = 0;
        for (const EditorEntity& entity : document_.GetEntities()) {
            if (entity.visible) {
                ++visible_entities;
            }
            if (entity.has_mesh) {
                ++mesh_components;
            }
            if (entity.has_camera) {
                ++camera_components;
            }
            if (entity.has_light) {
                ++light_components;
            }
            if (entity.has_physics_body) {
                ++physics_components;
            }
        }
        ui.Separator();
        ui.TextFormat(
            "Editor entities: %llu/%llu visible",
            static_cast<unsigned long long>(visible_entities),
            static_cast<unsigned long long>(document_.GetEntities().size()));
        ui.TextFormat("Components: %llu mesh, %llu camera, %llu light",
                      static_cast<unsigned long long>(mesh_components),
                      static_cast<unsigned long long>(camera_components),
                      static_cast<unsigned long long>(light_components));
        ui.TextFormat("Physics components: %llu",
                      static_cast<unsigned long long>(physics_components));
        ui.TextFormat("Runtime bridge nodes: %llu",
                      static_cast<unsigned long long>(
                          runtime_bridge_.GetRuntimeNodeCount()));
        ui.TextFormat(
            "Physics bodies: %llu%s",
            static_cast<unsigned long long>(
                runtime_bridge_.GetPhysicsBodyCount()),
            physics_preview_enabled_ ? "" : " (preview off)");
    }
    ui.EndWindow();
}

void EditorApp::RefreshAssets() {
    std::string error;
    if (!asset_database_.Scan(asset_root_, &error)) {
        AddLog("Error", error.empty() ? "Failed to scan assets" : error);
        return;
    }
    EditorAssetImportSettingsSyncResult import_settings_result;
    const bool import_settings_saved = SyncEditorAssetImportSettings(
        asset_root_, asset_database_.GetAssets(), &asset_import_settings_,
        &import_settings_result);
    if (!import_settings_result.load_error.empty()) {
        AddLog(
            "Warn",
            "Asset import settings load failed; regenerated defaults: " +
                import_settings_result.load_error);
    }
    if (!import_settings_saved) {
        AddLog(
            "Warn", import_settings_result.save_error.empty() ?
                "Failed to save asset import settings" :
                "Failed to save asset import settings: " +
                    import_settings_result.save_error);
    } else {
        AddLog(
            "Info", "Asset import settings updated: " +
                std::to_string(import_settings_result.reconcile.added) +
                " added, " +
                std::to_string(import_settings_result.reconcile.retained) +
                " retained, " +
                std::to_string(import_settings_result.reconcile.removed) +
                " removed");
    }
    EditorAssetManifestSyncResult manifest_result;
    const bool manifest_saved = SyncEditorAssetManifest(
        asset_root_, asset_database_.GetAssets(), &asset_manifest_,
        &manifest_result);
    if (!manifest_result.load_error.empty()) {
        AddLog(
            "Warn", "Asset manifest load failed; regenerated GUIDs: " +
                manifest_result.load_error);
    }
    if (!manifest_saved) {
        AddLog(
            "Warn", manifest_result.save_error.empty() ?
                "Failed to save asset manifest" :
                "Failed to save asset manifest: " +
                    manifest_result.save_error);
    } else {
        AddLog(
            "Info", "Asset manifest updated: " +
                std::to_string(manifest_result.reconcile.added) +
                " added, " +
                std::to_string(manifest_result.reconcile.retained) +
                " retained, " +
                std::to_string(manifest_result.reconcile.removed) +
                " removed");
    }
    asset_dependency_graph_ = BuildAssetDependencyGraph(asset_database_);
    for (const EditorAssetDependencyDiagnostic& diagnostic :
         asset_dependency_graph_.diagnostics) {
        AddLog(
            "Warn", "Asset dependency scan: " + diagnostic.source_path +
                ": " + diagnostic.message);
    }
    asset_preview_cache_.Clear();
    ResetAssetPreview();
    ResetAssetValidation();
    AddLog("Info", "Scanned assets: " +
        std::to_string(asset_database_.GetAssets().size()));
    if (!selected_asset_path_.empty()) {
        const auto it = std::find_if(
            asset_database_.GetAssets().begin(),
            asset_database_.GetAssets().end(),
            [this](const EditorAssetRecord& asset) {
                return asset.relative_path == selected_asset_path_;
            });
        if (it == asset_database_.GetAssets().end()) {
            selected_asset_path_.clear();
            ResetAssetPreview();
            ResetAssetValidation();
        }
    }
    if (!selected_asset_directory_.empty() &&
        std::find(
            asset_database_.GetDirectories().begin(),
            asset_database_.GetDirectories().end(),
            selected_asset_directory_) ==
            asset_database_.GetDirectories().end()) {
        selected_asset_directory_.clear();
    }
}

bool EditorApp::TryRefreshAssets(std::string_view action) {
    if (HasDirtyMaterialAssetPreview()) {
        const std::string message =
            BuildMaterialAssetDirtyDraftMessage(action);
        asset_preview_.material_edit_status = message;
        AddLog("Info", message);
        return false;
    }

    RefreshAssets();
    return true;
}

bool EditorApp::SaveAssetImportSettings(std::string_view action) {
    if (asset_root_.empty()) {
        AddLog("Error",
               "Cannot save asset import settings: asset root is not set");
        return false;
    }

    std::string error;
    if (!asset_import_settings_.Save(
            EditorAssetImportSettingsPath(asset_root_), &error)) {
        const std::string message =
            "Failed to save asset import settings while " +
            std::string(action) +
            (error.empty() ? std::string() : ": " + error);
        AddLog("Error", message);
        SetProjectStatus("Error", message);
        return false;
    }

    AddLog("Info", "Saved asset import settings");
    return true;
}

void EditorApp::CreateMaterialAsset() {
    if (!EnsureEditMode("creating material assets")) {
        return;
    }
    if (asset_root_.empty()) {
        AddLog("Error", "Cannot create material asset: asset root is not set");
        return;
    }
    const EditorMaterialAssetDraftActionDecision create_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::CreateNewMaterial,
            asset_preview_.type == EditorAssetType::Material &&
                asset_preview_.material_dirty);
    if (!create_decision.enabled) {
        AddLog("Info", std::string(create_decision.inline_message));
        return;
    }

    const std::string target_directory =
        selected_asset_directory_.empty() ? "materials" :
                                            selected_asset_directory_;
    const std::filesystem::path material_directory =
        (asset_root_ / target_directory).lexically_normal();

    std::error_code error;
    std::filesystem::create_directories(material_directory, error);
    if (error) {
        AddLog("Error", "Failed to create material asset directory: " +
                            error.message());
        return;
    }

    EditorMaterialAsset material;
    const std::filesystem::path material_path =
        BuildUniqueMaterialAssetPath(material_directory, material.name);

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(material_path, material);
    if (!save_result.success) {
        AddLog("Error", "Failed to create material asset: " +
                            save_result.error);
        return;
    }

    const std::filesystem::path relative_path =
        MakeProjectRelativePath(asset_root_, material_path);
    const std::string material_asset_path =
        NormalizeAssetReferenceString(relative_path.generic_string());
    if (material_asset_path.empty()) {
        AddLog("Error", "Failed to build material asset reference path");
        return;
    }

    asset_preview_cache_.Invalidate(material_asset_path,
                                    EditorAssetType::Material);
    RefreshAssets();
    SelectAssetInBrowser(material_asset_path);
    AddLog("Info", "Created material asset: " + material_asset_path);
}

void EditorApp::DuplicateMaterialAsset(const EditorAssetRecord& asset) {
    if (!EnsureEditMode("duplicating material assets")) {
        return;
    }
    if (asset.type != EditorAssetType::Material) {
        AddLog("Info", "Only material assets can be duplicated here");
        return;
    }
    if (asset_root_.empty()) {
        AddLog("Error",
               "Cannot duplicate material asset: asset root is not set");
        return;
    }

    const bool material_dirty =
        asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == EditorAssetType::Material &&
        asset_preview_.material_dirty;
    const EditorMaterialAssetDraftActionDecision duplicate_decision =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::DuplicateMaterialAsset,
            material_dirty);
    if (!duplicate_decision.enabled) {
        asset_preview_.material_edit_status =
            std::string(duplicate_decision.inline_message);
        AddLog("Info", asset_preview_.material_edit_status);
        return;
    }

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetLoadResult load_result =
        serializer.Load(asset.absolute_path);
    if (!load_result.success) {
        AddLog("Warn", "Failed to load material for duplication: " +
                           (load_result.error.empty() ? asset.relative_path :
                            load_result.error));
        return;
    }

    EditorMaterialAsset material = load_result.material;
    material.name = BuildDuplicatedMaterialAssetName(material.name);

    std::filesystem::path material_directory =
        asset.absolute_path.parent_path();
    if (material_directory.empty()) {
        material_directory = (asset_root_ / "materials").lexically_normal();
    }
    std::error_code error;
    std::filesystem::create_directories(material_directory, error);
    if (error) {
        AddLog("Error", "Failed to create material asset directory: " +
                            error.message());
        return;
    }

    const std::filesystem::path material_path =
        BuildUniqueMaterialAssetPath(material_directory, material.name);
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(material_path, material);
    if (!save_result.success) {
        AddLog("Error", "Failed to duplicate material asset: " +
                            save_result.error);
        return;
    }

    const std::filesystem::path relative_path =
        MakeProjectRelativePath(asset_root_, material_path);
    const std::string material_asset_path =
        NormalizeAssetReferenceString(relative_path.generic_string());
    if (material_asset_path.empty()) {
        AddLog("Error", "Failed to build duplicated material asset path");
        return;
    }

    asset_preview_cache_.Invalidate(material_asset_path,
                                    EditorAssetType::Material);
    RefreshAssets();
    SelectAssetInBrowser(material_asset_path);
    AddLog("Info", "Duplicated material asset: " + material_asset_path);
}

void EditorApp::SelectAssetInBrowser(std::string_view relative_path) {
    const std::string normalized =
        NormalizeAssetReferenceString(relative_path);
    if (normalized.empty()) {
        return;
    }
    if (!TrySelectAssetInBrowser(normalized, "selecting another asset")) {
        return;
    }

    show_asset_browser_ = true;

    const auto asset_it = std::find_if(
        asset_database_.GetAssets().begin(),
        asset_database_.GetAssets().end(),
        [&normalized](const EditorAssetRecord& asset) {
            return asset.relative_path == normalized;
        });
    if (asset_it != asset_database_.GetAssets().end()) {
        selected_asset_directory_ = asset_it->directory;
        AddLog("Info", "Selected asset: " + normalized);
        return;
    }

    selected_asset_directory_.clear();
    AddLog("Warn", "Asset is not in the current scan: " + normalized);
}

void EditorApp::CreateEntityFromAsset(const EditorAssetRecord& asset) {
    if (!EnsureEditMode("creating entities from assets")) {
        return;
    }

    if (asset.type != EditorAssetType::GLTF) {
        AddLog("Info", "Only glTF entity creation is implemented");
        return;
    }

    ApplyDocumentEdit(
        "Create glTF Entity",
        [this, asset]() {
            EditorEntity& entity =
                document_.CreateEntity(asset.filename);
            const EditorEntityId id = entity.id;
            EditorMeshComponentData mesh;
            mesh.kind = "gltf";
            mesh.name = asset.filename;
            mesh.path = GameResourceIdentifier(asset.relative_path);
            if (!document_.AddMeshComponent(id, std::move(mesh))) {
                return false;
            }
            selected_entity_id_ = id;
            return true;
        });
    AddLog("Info", "Created glTF entity: " + asset.relative_path);
}

void EditorApp::ApplyGLTFAssetToSelection(const EditorAssetRecord& asset) {
    if (!EnsureEditMode("applying glTF assets")) {
        return;
    }

    if (asset.type != EditorAssetType::GLTF) {
        AddLog("Info", "Only glTF assets can replace MeshRenderer models");
        return;
    }

    const EditorEntityId id = selected_entity_id_;
    const EditorEntity* selected_entity = document_.FindEntity(id);
    if (!selected_entity || !selected_entity->has_mesh) {
        AddLog("Warn",
               "Select an entity with a MeshRenderer before applying a glTF");
        return;
    }

    ApplyDocumentEdit(
        "Apply glTF Model",
        [this, id, asset]() {
            const EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh) {
                return false;
            }

            EditorMeshComponentData mesh = entity->mesh;
            const bool was_gltf = mesh.kind == "gltf";
            mesh.kind = "gltf";
            mesh.name = asset.filename;
            mesh.path = GameResourceIdentifier(asset.relative_path);
            mesh.albedo_texture_path.clear();
            mesh.material_asset_path.clear();
            mesh.submesh = 0;
            if (!was_gltf) {
                mesh.override_material = false;
            }
            if (!document_.SetMeshComponent(id, std::move(mesh))) {
                return false;
            }
            selected_entity_id_ = id;
            return true;
        });
    AddLog("Info", "Applied glTF model: " + asset.relative_path);
}

void EditorApp::ApplyTextureAssetToSelection(
    const EditorAssetRecord& asset) {
    if (!EnsureEditMode("applying texture assets")) {
        return;
    }

    if (asset.type != EditorAssetType::Texture) {
        AddLog("Info", "Only texture assets can be applied as albedo");
        return;
    }

    const EditorEntityId id = selected_entity_id_;
    const EditorEntity* selected_entity = document_.FindEntity(id);
    if (!selected_entity || !selected_entity->has_mesh ||
        selected_entity->mesh.kind != "procedural") {
        AddLog("Warn",
               "Select a procedural MeshRenderer before applying a texture");
        return;
    }

    ApplyDocumentEdit(
        "Apply Albedo Texture",
        [this, id, asset]() {
            const EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh ||
                entity->mesh.kind != "procedural") {
                return false;
            }
            EditorMeshComponentData mesh = entity->mesh;
            mesh.albedo_texture_path =
                GameResourceIdentifier(asset.relative_path);
            mesh.material_asset_path.clear();
            return document_.SetMeshComponent(id, std::move(mesh));
        });
    AddLog("Info", "Applied texture: " + asset.relative_path);
}

void EditorApp::CreateMaterialAssetFromTexture(
    const EditorAssetRecord& asset) {
    if (!EnsureEditMode("creating material assets from textures")) {
        return;
    }

    if (asset.type != EditorAssetType::Texture) {
        AddLog("Info", "Only texture assets can create material assets");
        return;
    }
    if (asset_root_.empty()) {
        AddLog("Error", "Cannot create material asset: asset root is not set");
        return;
    }

    const std::filesystem::path material_directory =
        (asset_root_ / "materials").lexically_normal();
    std::error_code error;
    std::filesystem::create_directories(material_directory, error);
    if (error) {
        AddLog("Error", "Failed to create material asset directory: " +
                            error.message());
        return;
    }

    const EditorMaterialAsset material =
        MaterialAssetFromTexture(
            GameResourceIdentifier(asset.relative_path));
    const std::filesystem::path material_path =
        BuildUniqueMaterialAssetPath(material_directory, material.name);

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(material_path, material);
    if (!save_result.success) {
        AddLog("Error", "Failed to create material asset: " +
                            save_result.error);
        return;
    }

    const std::filesystem::path relative_path =
        MakeProjectRelativePath(asset_root_, material_path);
    const std::string material_asset_path =
        NormalizeAssetReferenceString(relative_path.generic_string());
    if (material_asset_path.empty()) {
        AddLog("Error", "Failed to build material asset reference path");
        return;
    }

    asset_preview_cache_.Invalidate(material_asset_path,
                                    EditorAssetType::Material);
    RefreshAssets();
    SelectAssetInBrowser(material_asset_path);
    AddLog("Info",
           "Created material asset from texture: " + material_asset_path);
}

void EditorApp::ApplyMaterialAssetToSelection(
    const EditorAssetRecord& asset) {
    if (!EnsureEditMode("applying material assets")) {
        return;
    }

    if (asset.type != EditorAssetType::Material) {
        AddLog("Info", "Only material assets can be applied as materials");
        return;
    }

    const EditorEntityId id = selected_entity_id_;
    const EditorEntity* selected_entity = document_.FindEntity(id);
    if (!selected_entity || !selected_entity->has_mesh) {
        AddLog("Warn",
               "Select an entity with a MeshRenderer before applying a material");
        return;
    }

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetLoadResult result =
        serializer.Load(asset.absolute_path);
    if (!result.success) {
        AddLog("Warn", "Failed to load material: " +
                           (result.error.empty() ? asset.relative_path :
                            result.error));
        return;
    }

    ApplyDocumentEdit(
        "Apply Material",
        [this, id, material = result.material,
         material_asset_path = asset.relative_path]() {
            const EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh) {
                return false;
            }

            EditorMeshComponentData mesh = entity->mesh;
            ApplyMaterialAssetToMesh(
                &mesh, material, material_asset_path);
            if (!document_.SetMeshComponent(id, std::move(mesh))) {
                return false;
            }
            selected_entity_id_ = id;
            return true;
        });
    AddLog("Info", "Applied material: " + asset.relative_path);
}

bool EditorApp::SaveSelectedMaterialAsset(
    const EditorAssetRecord& asset) {
    if (!EnsureEditMode("editing material assets")) {
        return false;
    }

    if (asset.type != EditorAssetType::Material) {
        AddLog("Info", "Only material assets can be edited here");
        return false;
    }
    if (!asset_preview_.attempted ||
        asset_preview_.relative_path != asset.relative_path ||
        asset_preview_.type != asset.type) {
        AddLog("Warn", "Material asset preview is not ready to save");
        return false;
    }

    EditorMaterialAsset material;
    material.name = asset_preview_.material_name.empty() ?
        "Material" : asset_preview_.material_name;
    material.base_color = asset_preview_.material_base_color;
    material.roughness = asset_preview_.material_roughness;
    material.metallic = asset_preview_.material_metallic;
    material.albedo_texture_path = GameResourceIdentifier(
        asset_preview_.material_albedo_texture_path);

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult result =
        serializer.Save(asset.absolute_path, material);
    if (!result.success) {
        asset_preview_.material_edit_status =
            "Save failed: " + result.error;
        AddLog("Error", asset_preview_.material_edit_status);
        return false;
    }

    asset_preview_.material_dirty = false;
    asset_preview_.material_edit_status = "Saved material asset";
    AddLog("Info", "Saved material asset: " + asset.relative_path);
    asset_preview_cache_.Invalidate(asset.relative_path,
                                    EditorAssetType::Material);
    RefreshAssets();
    return true;
}

void EditorApp::ReloadMaterialAssetSceneReferences(
    const EditorAssetRecord& asset) {
    if (!EnsureEditMode("reloading material asset references")) {
        return;
    }

    if (asset.type != EditorAssetType::Material) {
        AddLog("Info", "Only material assets can reload scene references");
        return;
    }
    if (asset_preview_.attempted &&
        asset_preview_.relative_path == asset.relative_path &&
        asset_preview_.type == asset.type &&
        asset_preview_.material_dirty) {
        AddLog("Warn",
               "Save or discard material changes before reloading scene references");
        return;
    }

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetLoadResult result =
        serializer.Load(asset.absolute_path);
    if (!result.success) {
        AddLog("Warn", "Failed to load material: " +
                           (result.error.empty() ? asset.relative_path :
                            result.error));
        return;
    }

    size_t applied_count = 0;
    ApplyDocumentEdit(
        "Reload Material Asset References",
        [this, material = result.material,
         material_asset_path = asset.relative_path, &applied_count]() {
            applied_count = ApplyMaterialAssetToDocumentMeshes(
                &document_, material, material_asset_path);
            return applied_count > 0;
        });

    if (applied_count == 0) {
        AddLog("Info", "No scene MeshRenderers reference material: " +
                           asset.relative_path);
        return;
    }

    AddLog("Info",
           "Reloaded material asset on " +
               std::to_string(applied_count) + " MeshRenderer(s): " +
               asset.relative_path);
}

void EditorApp::SaveSelectedMeshMaterialAsAsset(const EditorEntityId& id) {
    if (!EnsureEditMode("saving material assets")) {
        return;
    }

    const EditorEntity* selected_entity = document_.FindEntity(id);
    if (!selected_entity || !selected_entity->has_mesh) {
        AddLog("Warn",
               "Select an entity with a MeshRenderer before saving a material");
        return;
    }
    if (asset_root_.empty()) {
        AddLog("Error", "Cannot save material asset: asset root is not set");
        return;
    }

    std::string material_name = selected_entity->name;
    if (material_name.empty()) {
        material_name = selected_entity->mesh.name;
    }
    const EditorMaterialAsset material =
        MaterialAssetFromMesh(selected_entity->mesh, material_name);
    const std::filesystem::path material_directory =
        (asset_root_ / "materials").lexically_normal();

    std::error_code error;
    std::filesystem::create_directories(material_directory, error);
    if (error) {
        AddLog("Error", "Failed to create material asset directory: " +
                            error.message());
        return;
    }

    const std::filesystem::path material_path =
        BuildUniqueMaterialAssetPath(material_directory, material.name);
    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(material_path, material);
    if (!save_result.success) {
        AddLog("Error", "Failed to save material asset: " +
                            save_result.error);
        return;
    }

    const std::filesystem::path relative_path =
        MakeProjectRelativePath(asset_root_, material_path);
    const std::string material_asset_path =
        NormalizeAssetReferenceString(relative_path.generic_string());
    if (material_asset_path.empty()) {
        AddLog("Error", "Failed to build material asset reference path");
        return;
    }

    ApplyDocumentEdit(
        "Save Material Asset",
        [this, id, material, material_asset_path]() {
            const EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh) {
                return false;
            }
            EditorMeshComponentData mesh = entity->mesh;
            ApplyMaterialAssetToMesh(&mesh, material, material_asset_path);
            if (!document_.SetMeshComponent(id, std::move(mesh))) {
                return false;
            }
            selected_entity_id_ = id;
            return true;
        });
    asset_preview_cache_.Invalidate(material_asset_path,
                                    EditorAssetType::Material);
    RefreshAssets();
    SelectAssetInBrowser(material_asset_path);
    AddLog("Info", "Saved material asset: " + material_asset_path);
}

void EditorApp::ReloadMaterialAssetReference(const EditorEntityId& id) {
    if (!EnsureEditMode("reloading material assets")) {
        return;
    }

    const EditorEntity* selected_entity = document_.FindEntity(id);
    if (!selected_entity || !selected_entity->has_mesh) {
        AddLog("Warn",
               "Select an entity with a MeshRenderer before reloading a material");
        return;
    }

    const std::string material_asset_path =
        NormalizeAssetReferenceString(selected_entity->mesh.material_asset_path);
    if (material_asset_path.empty()) {
        AddLog("Info", "Selected MeshRenderer has no material asset reference");
        return;
    }

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetLoadResult result =
        serializer.Load((asset_root_ / material_asset_path).lexically_normal());
    if (!result.success) {
        AddLog("Warn", "Failed to reload material: " +
                           (result.error.empty() ? material_asset_path :
                            result.error));
        return;
    }

    ApplyDocumentEdit(
        "Reload Material Asset",
        [this, id, material = result.material, material_asset_path]() {
            const EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh ||
                NormalizeAssetReferenceString(
                    entity->mesh.material_asset_path) !=
                    material_asset_path) {
                return false;
            }

            EditorMeshComponentData mesh = entity->mesh;
            ApplyMaterialAssetToMesh(
                &mesh, material, material_asset_path);
            if (!document_.SetMeshComponent(id, std::move(mesh))) {
                return false;
            }
            selected_entity_id_ = id;
            return true;
        });
    AddLog("Info", "Reloaded material asset: " + material_asset_path);
}

void EditorApp::ApplyEnvironmentAsset(const EditorAssetRecord& asset) {
    if (!EnsureEditMode("applying environment assets")) {
        return;
    }

    if (asset.type != EditorAssetType::Environment) {
        AddLog("Info", "Only environment assets can be applied to scene IBL");
        return;
    }

    ApplyDocumentEdit(
        "Apply Environment",
        [this, asset]() {
            EditorEnvironmentData environment = document_.GetEnvironment();
            environment.enabled = true;
            environment.path = GameResourceIdentifier(asset.relative_path);
            environment.intensity = std::max(0.0f, environment.intensity);
            environment.cube_face_size =
                std::max<uint32_t>(16, environment.cube_face_size);
            document_.SetEnvironment(environment);
            return true;
        });
    AddLog("Info", "Applied environment: " + asset.relative_path);
}

void EditorApp::ClearAssetReference(
    const EditorAssetReference& reference) {
    if (!EnsureEditMode("clearing asset references")) {
        return;
    }
    if (!CanClearAssetReference(reference)) {
        AddLog("Info", "This asset reference cannot be cleared directly");
        return;
    }

    if (reference.type == EditorAssetType::Environment &&
        reference.usage_label == "Environment Map") {
        ClearEnvironment();
        return;
    }

    if (reference.type == EditorAssetType::Texture &&
        reference.usage_label == "Albedo Texture") {
        const EditorEntityId source_entity_id =
            reference.source_entity_id;
        const std::string referenced_path = reference.relative_path;
        ApplyDocumentEdit(
            "Clear Albedo Texture Reference",
            [this, source_entity_id, referenced_path]() {
                const EditorEntity* entity =
                    document_.FindEntity(source_entity_id);
                if (!entity || !entity->has_mesh ||
                    NormalizeAssetReferenceString(
                        entity->mesh.albedo_texture_path) !=
                        referenced_path) {
                    return false;
                }
                EditorMeshComponentData mesh = entity->mesh;
                mesh.albedo_texture_path.clear();
                if (!document_.SetMeshComponent(
                        source_entity_id, std::move(mesh))) {
                    return false;
                }
                selected_entity_id_ = source_entity_id;
                return true;
            });
        AddLog("Info", "Cleared albedo texture reference");
        return;
    }

    if (reference.type == EditorAssetType::Material &&
        reference.usage_label == "Material Asset") {
        const EditorEntityId source_entity_id =
            reference.source_entity_id;
        const std::string referenced_path = reference.relative_path;
        ApplyDocumentEdit(
            "Clear Material Asset Reference",
            [this, source_entity_id, referenced_path]() {
                const EditorEntity* entity =
                    document_.FindEntity(source_entity_id);
                if (!entity || !entity->has_mesh ||
                    NormalizeAssetReferenceString(
                        entity->mesh.material_asset_path) !=
                        referenced_path) {
                    return false;
                }
                EditorMeshComponentData mesh = entity->mesh;
                mesh.material_asset_path.clear();
                if (!document_.SetMeshComponent(
                        source_entity_id, std::move(mesh))) {
                    return false;
                }
                selected_entity_id_ = source_entity_id;
                return true;
            });
        AddLog("Info", "Cleared material asset reference");
    }
}

void EditorApp::ClearBrokenAssetReferences(
    const std::vector<EditorAssetReference>& references,
    EditorAssetReferenceFilter filter) {
    if (!EnsureEditMode("clearing asset references")) {
        return;
    }

    std::vector<EditorAssetReference> clearable_references;
    clearable_references.reserve(references.size());
    for (const EditorAssetReference& reference : references) {
        if (CanClearBrokenAssetReference(reference) &&
            AssetReferenceMatchesFilter(reference, filter)) {
            clearable_references.push_back(reference);
        }
    }

    if (clearable_references.empty()) {
        AddLog("Info", "No clearable broken asset references");
        return;
    }

    size_t cleared_count = 0;
    ApplyDocumentEdit(
        "Clear Broken Asset References",
        [this, clearable_references = std::move(clearable_references),
         &cleared_count]() {
            EditorEntityId last_source_entity_id;
            for (const EditorAssetReference& reference :
                 clearable_references) {
                if (reference.type == EditorAssetType::Environment &&
                    reference.usage_label == "Environment Map") {
                    const EditorEnvironmentData& environment =
                        document_.GetEnvironment();
                    if (environment.enabled &&
                        NormalizeAssetReferenceString(environment.path) ==
                            reference.relative_path) {
                        document_.SetEnvironment(EditorEnvironmentData{});
                        ++cleared_count;
                    }
                    continue;
                }

                if (reference.type == EditorAssetType::Material &&
                    reference.usage_label == "Material Asset") {
                    const EditorEntity* entity =
                        document_.FindEntity(reference.source_entity_id);
                    if (!entity || !entity->has_mesh ||
                        NormalizeAssetReferenceString(
                            entity->mesh.material_asset_path) !=
                            reference.relative_path) {
                        continue;
                    }

                    EditorMeshComponentData mesh = entity->mesh;
                    mesh.material_asset_path.clear();
                    if (document_.SetMeshComponent(
                            reference.source_entity_id, std::move(mesh))) {
                        ++cleared_count;
                        last_source_entity_id = reference.source_entity_id;
                    }
                    continue;
                }

                if (reference.type != EditorAssetType::Texture ||
                    reference.usage_label != "Albedo Texture") {
                    continue;
                }

                const EditorEntity* entity =
                    document_.FindEntity(reference.source_entity_id);
                if (!entity || !entity->has_mesh ||
                    NormalizeAssetReferenceString(
                        entity->mesh.albedo_texture_path) !=
                        reference.relative_path) {
                    continue;
                }

                EditorMeshComponentData mesh = entity->mesh;
                mesh.albedo_texture_path.clear();
                if (document_.SetMeshComponent(reference.source_entity_id,
                                               std::move(mesh))) {
                    ++cleared_count;
                    last_source_entity_id = reference.source_entity_id;
                }
            }

            if (!last_source_entity_id.empty()) {
                selected_entity_id_ = last_source_entity_id;
            }
            return cleared_count > 0;
        });

    if (cleared_count > 0) {
        AddLog("Info", "Cleared " + std::to_string(cleared_count) +
                           " broken asset reference(s)");
    } else {
        AddLog("Info", "No clearable broken asset references");
    }
}

void EditorApp::ClearEnvironment() {
    if (!EnsureEditMode("clearing the environment")) {
        return;
    }

    ApplyDocumentEdit(
        "Clear Environment",
        [this]() {
            document_.SetEnvironment(EditorEnvironmentData{});
            return true;
        });
    AddLog("Info", "Cleared environment");
}

void EditorApp::DropAssetOnViewport(std::string_view asset_path) {
    if (!EnsureEditMode("dropping assets into the viewport")) {
        return;
    }

    const auto asset_it = std::find_if(
        asset_database_.GetAssets().begin(),
        asset_database_.GetAssets().end(),
        [asset_path](const EditorAssetRecord& asset) {
            return asset.relative_path == asset_path;
        });
    if (asset_it == asset_database_.GetAssets().end()) {
        AddLog("Warn", "Dropped unknown asset: " + std::string(asset_path));
        return;
    }

    if (BlockDirtyMaterialAssetPreview(
            "dropping assets into the viewport", false)) {
        return;
    }

    const EditorViewportAssetDropDecision drop_decision =
        DecideEditorViewportAssetDrop(asset_it->type);
    selected_asset_path_ = asset_it->relative_path;
    switch (drop_decision.action) {
        case EditorViewportAssetDropAction::CreateGltfEntity:
            CreateEntityFromAsset(*asset_it);
            break;
        case EditorViewportAssetDropAction::ApplyTextureToSelection:
            ApplyTextureAssetToSelection(*asset_it);
            break;
        case EditorViewportAssetDropAction::ApplyMaterialToSelection:
            ApplyMaterialAssetToSelection(*asset_it);
            break;
        case EditorViewportAssetDropAction::ApplyEnvironment:
            ApplyEnvironmentAsset(*asset_it);
            break;
        case EditorViewportAssetDropAction::LoadScene:
            RequestProjectAction(ProjectAction::LoadScene, {},
                                 asset_it->absolute_path);
            break;
        case EditorViewportAssetDropAction::None:
        default: {
            const std::string reason =
                drop_decision.unavailable_reason.empty() ?
                    "Viewport drop is not implemented for this asset type" :
                    std::string(drop_decision.unavailable_reason);
            AddLog("Info",
                   reason + ": " + asset_it->relative_path);
            break;
        }
    }
}

void EditorApp::SetProjectStatus(std::string level, std::string message) {
    project_status_level_ = level;
    project_status_message_ = message;
    AddLog(std::move(level), std::move(message));
}

void EditorApp::AddLog(std::string level, std::string message) {
    log_entries_.Add(std::move(level), std::move(message));
}

}  // namespace leisure::editor
