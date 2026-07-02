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
#include <leisure/editor/asset_reference.h>
#include <leisure/editor/editor_bounds.h>
#include <leisure/editor/editor_gizmo.h>
#include <leisure/editor/editor_transform.h>
#include <leisure/input/input_device.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/render/render_graph.h>
#include <leisure/render/render_texture.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/scene.h>
#include <leisure/serialization/save_system.h>
#include <leisure/serialization/serialization_value.h>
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
constexpr size_t kMaxRecentProjects = 6;
constexpr uint32_t kEditorSettingsSchemaVersion = 1;

std::filesystem::path ExecutableDir(int argc, char** argv) {
    std::filesystem::path executable_path =
        (argc > 0 && argv && argv[0] && argv[0][0] != '\0')
            ? std::filesystem::path(argv[0])
            : std::filesystem::current_path();

    if (!executable_path.is_absolute()) {
        executable_path = std::filesystem::current_path() / executable_path;
    }

    std::error_code error;
    std::filesystem::path canonical_path =
        std::filesystem::weakly_canonical(executable_path, error);
    if (!error) {
        executable_path = canonical_path;
    }

    if (executable_path.has_parent_path()) {
        return executable_path.parent_path();
    }
    return std::filesystem::current_path();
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

std::filesystem::path UserConfigDirectory() {
#if defined(_WIN32)
    if (const char* app_data = std::getenv("APPDATA")) {
        if (app_data[0] != '\0') {
            return std::filesystem::path(app_data) / "Leisure Engine";
        }
    }
    if (const char* profile = std::getenv("USERPROFILE")) {
        if (profile[0] != '\0') {
            return std::filesystem::path(profile) / ".leisure_engine";
        }
    }
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        if (xdg_config_home[0] != '\0') {
            return std::filesystem::path(xdg_config_home) / "leisure_engine";
        }
    }
    if (const char* home = std::getenv("HOME")) {
        if (home[0] != '\0') {
            return std::filesystem::path(home) / ".leisure_engine";
        }
    }
#endif
    return std::filesystem::current_path() / ".leisure_engine";
}

bool RegularFileExists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::string JoinSearchPaths(const ResourceManager& resources) {
    const std::vector<std::string>& search_paths = resources.GetSearchPaths();
    if (search_paths.empty()) {
        return "<none>";
    }

    std::ostringstream stream;
    for (size_t index = 0; index < search_paths.size(); ++index) {
        if (index > 0) {
            stream << ", ";
        }
        stream << search_paths[index];
    }
    return stream.str();
}

std::string EnvironmentAssetDiagnostic(
    const ResourceManager& resources, std::string_view requested_path) {
    const std::string requested(requested_path);
    const std::string resolved = resources.ResolvePath(requested);
    std::ostringstream stream;
    stream << "environment map (requested '" << requested
           << "', resolved '" << resolved
           << "', search paths: " << JoinSearchPaths(resources) << ")";
    return stream.str();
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
    return reference.exists ? "available" : "missing";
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

void ApplyDefaultLight(EditorEntity& entity, EditorLightType type) {
    entity.has_light = true;
    entity.light = EditorLightComponentData{};
    entity.light.type = type;
    entity.light.color = Vec3(1.0f);

    switch (type) {
    case EditorLightType::Ambient:
        entity.light.intensity = 0.2f;
        break;
    case EditorLightType::Directional:
        entity.light.color = Vec3(1.0f, 0.96f, 0.9f);
        entity.light.intensity = 1.2f;
        entity.light.direction =
            Normalize(Vec3(-0.4f, -1.0f, -0.5f));
        break;
    case EditorLightType::Point:
        entity.light.color = Vec3(1.0f, 0.86f, 0.68f);
        entity.light.intensity = 4.0f;
        entity.light.position = Vec3(0.0f, 2.0f, 0.0f);
        entity.light.range = 8.0f;
        entity.transform.position = entity.light.position;
        break;
    case EditorLightType::Spot:
        entity.light.color = Vec3(1.0f, 0.92f, 0.78f);
        entity.light.intensity = 6.0f;
        entity.light.position = Vec3(0.0f, 3.0f, 2.0f);
        entity.light.direction =
            Normalize(Vec3(0.0f, -1.0f, -0.35f));
        entity.light.range = 12.0f;
        entity.transform.position = entity.light.position;
        break;
    case EditorLightType::Area:
        entity.light.color = Vec3(0.85f, 0.92f, 1.0f);
        entity.light.intensity = 3.0f;
        entity.light.position = Vec3(0.0f, 3.0f, 0.0f);
        entity.light.direction = Vec3(0.0f, -1.0f, 0.0f);
        entity.light.range = 10.0f;
        entity.transform.position = entity.light.position;
        break;
    }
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
    executable_dir_ = ExecutableDir(argc, argv);
    project_root_ = executable_dir_;
    asset_root_ = project_root_ / "assets";
    current_scene_path_ = project_root_ / "editor_scene.lescene";
    project_ = EditorProject::CreateDefault(project_root_);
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
    config.shader_directory = (executable_dir_ / "shaders").string();
    config.asset_search_paths.push_back(asset_root_.string());
    config.enable_physics = true;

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
            if (project_action_guard_.HasPendingAction()) {
                show_project_panel_ = true;
                return false;
            }
            if (document_.IsDirty()) {
                RequestProjectAction(ProjectAction::Exit);
                return false;
            }
            return true;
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
        physics_preview_enabled_ ? engine_.GetPhysicsWorld() : nullptr;
    context.editor_camera = &editor_camera_;
    context.shader_directory = executable_dir_ / "shaders";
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
            const std::string resolved =
                resources->ResolvePath(environment.path);
            if (!RegularFileExists(resolved)) {
                AddLog("Error", "Missing " + EnvironmentAssetDiagnostic(
                    *resources, environment.path));
                return false;
            }
        }
        if (!engine_.LoadEnvironmentMap(
                environment.path, environment.cube_face_size,
                environment.intensity, environment.show_skybox)) {
            if (ResourceManager* resources = engine_.GetResourceManager()) {
                AddLog("Error", "Failed to load " +
                    EnvironmentAssetDiagnostic(*resources, environment.path));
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

    if (ResourceManager* resources = engine_.GetResourceManager()) {
        resources->SetSearchPaths({asset_root_.string()});
        resources->ClearCache();
    }
    if (RenderAssetManager* assets = engine_.GetRenderAssets()) {
        assets->ClearHandleCache();
    }
    selected_asset_directory_.clear();
    selected_asset_path_.clear();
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
    return UserConfigDirectory() / "editor_settings.json";
}

void EditorApp::LoadEditorSettings() {
    const std::filesystem::path settings_path = EditorSettingsPath();
    std::error_code error;
    if (!std::filesystem::exists(settings_path, error)) {
        return;
    }

    SaveSystem save_system({
        .current_schema_version = kEditorSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveLoadResult result = save_system.Load(settings_path);
    if (!result.success) {
        AddLog("Warn", "Failed to load editor settings: " + result.error);
        return;
    }

    recent_projects_.clear();
    const SerializationValue* recent =
        result.payload.Find("recent_projects");
    if (!recent || !recent->IsArray()) {
        return;
    }

    for (const SerializationValue& value : recent->AsArray()) {
        const std::string path = value.GetString();
        if (path.empty()) {
            continue;
        }
        const std::string normalized =
            PathInputString(NormalizeUserPath(path));
        if (std::find(recent_projects_.begin(), recent_projects_.end(),
                      normalized) != recent_projects_.end()) {
            continue;
        }
        recent_projects_.push_back(normalized);
        if (recent_projects_.size() >= kMaxRecentProjects) {
            break;
        }
    }

    if (result.used_backup) {
        AddLog("Warn", "Loaded editor settings from backup");
    }
}

void EditorApp::SaveEditorSettings() {
    SerializationValue settings = SerializationValue::MakeObject();
    SerializationValue recent = SerializationValue::MakeArray();
    for (const std::string& path : recent_projects_) {
        recent.AsArray().push_back(SerializationValue(path));
    }
    settings.Set("recent_projects", std::move(recent));

    SaveSystem save_system({
        .current_schema_version = kEditorSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result =
        save_system.Save(EditorSettingsPath(), settings);
    if (!result.success) {
        AddLog("Warn", "Failed to save editor settings: " + result.error);
    }
}

void EditorApp::AddRecentProject(const std::filesystem::path& root) {
    if (root.empty()) {
        return;
    }
    const std::string normalized =
        PathInputString(NormalizeUserPath(root.string()));
    recent_projects_.erase(
        std::remove(recent_projects_.begin(), recent_projects_.end(),
                    normalized),
        recent_projects_.end());
    recent_projects_.insert(recent_projects_.begin(), normalized);
    if (recent_projects_.size() > kMaxRecentProjects) {
        recent_projects_.resize(kMaxRecentProjects);
    }
    SaveEditorSettings();
}

void EditorApp::RequestProjectAction(
    ProjectAction action, std::filesystem::path root,
    std::filesystem::path scene_path) {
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
            camera_config.fov = camera_entity->camera.fov;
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
    camera_config.fov = entity.camera.fov;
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
    camera.fov = viewport_camera.fov;
    camera.near_plane = viewport_camera.near_plane;
    camera.far_plane = viewport_camera.far_plane;

    ApplyDocumentEdit(
        "Match Camera To Viewport",
        [this, entity_id, transform, camera]() {
            EditorEntity* target = document_.FindEntity(entity_id);
            if (!target || !target->has_camera) {
                return false;
            }
            target->transform = transform;
            target->camera = camera;
            document_.SetDirty(true);
            return true;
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
            const std::string resolved =
                resources->ResolvePath(entity.mesh.path);
            if (RegularFileExists(resolved)) {
                const std::shared_ptr<GLTFModel> model =
                    resources->LoadGLTF(entity.mesh.path);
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

void EditorApp::ApplyDocumentEdit(
    std::string name, const std::function<bool()>& edit) {
    if (!edit) {
        return;
    }

    EditorStateSnapshot before = MakeSnapshot();
    if (!edit()) {
        return;
    }
    EditorStateSnapshot after = MakeSnapshot();
    command_stack_.Push(std::move(name), std::move(before), std::move(after));
    RebuildRuntimeScene();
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
    const bool gizmo_consumed_input = HandleTranslateGizmoInput();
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
                RebuildRuntimeScene();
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
    frustum.vertical_fov = entity.camera.fov;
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
        const bool active_scene_camera =
            entity.id == document_.GetActiveCameraId();
        Vec4 color(0.88f, 0.9f, 0.94f, 0.55f);
        if (selected || hovered) {
            color = Vec4(0.28f, 0.85f, 1.0f, 0.95f);
        }
        if (active_scene_camera) {
            color = Vec4(1.0f, 0.78f, 0.24f, 0.95f);
        }
        const float thickness =
            selected || hovered || active_scene_camera ? 2.0f : 1.0f;

        for (const EditorCameraFrustumScreenLine& line : screen_lines) {
            if (!line.visible) {
                continue;
            }
            ui.DrawLine(line.from, line.to, color, thickness);
        }

        if (origin_visible) {
            ui.DrawCircleFilled(
                origin_screen,
                selected || hovered || active_scene_camera ? 5.0f : 4.0f,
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
        const Vec4 color =
            selected || hovered ?
                Vec4(1.0f, 0.92f, 0.18f, 0.95f) :
                LightOverlayColor(entity.light.type, 0.72f);
        const float thickness = selected || hovered ? 2.25f : 1.25f;

        for (const EditorLightOverlayScreenLine& line : screen_lines) {
            if (!line.visible) {
                continue;
            }
            ui.DrawLine(line.from, line.to, color, thickness);
        }

        if (origin_visible) {
            ui.DrawCircleFilled(
                origin_screen, selected || hovered ? 5.0f : 4.0f, color);
        }
    }
}

void EditorApp::DrawTranslateGizmo(ToolUI& ui) const {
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
    graph.AddPass(
        "Editor Viewport",
        [color_target, depth_target, &frame_data](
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
            builder.WriteColor(color_target);
            builder.WriteDepth(depth_target);
        },
        [color_target, depth_target, view_projection, camera_position, time](
            const RenderGraphContext& context) {
            SceneRenderPassDesc desc;
            desc.color_target = color_target;
            desc.depth_target = depth_target;
            desc.clear_color = Vec4(0.055f, 0.065f, 0.08f, 1.0f);
            desc.SetViewProjection(view_projection, camera_position, time);
            return context.renderer->RenderScenePass(
                context.command_buffer, context.image_index, desc);
        });
}

bool EditorApp::Undo() {
    if (!command_stack_.Undo(&document_, &selected_entity_id_)) {
        return false;
    }
    RebuildRuntimeScene();
    AddLog("Info", "Undo");
    return true;
}

bool EditorApp::Redo() {
    if (!command_stack_.Redo(&document_, &selected_entity_id_)) {
        return false;
    }
    RebuildRuntimeScene();
    AddLog("Info", "Redo");
    return true;
}

void EditorApp::DuplicateSelectedEntity() {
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
}

void EditorApp::DrawMainMenu(ToolUI& ui) {
    if (!ui.BeginMainMenuBar()) {
        return;
    }

    if (ui.BeginMenu("File")) {
        if (ui.MenuItem("New Scene", "Ctrl+N")) {
            RequestProjectAction(ProjectAction::NewScene);
        }
        if (ui.MenuItem("Load Scene", "Ctrl+O")) {
            RequestProjectAction(
                ProjectAction::LoadScene,
                {}, current_scene_path_);
        }
        if (ui.MenuItem("Save Scene", "Ctrl+S")) {
            SaveScene();
        }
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
        const bool can_undo = command_stack_.CanUndo();
        const bool can_redo = command_stack_.CanRedo();
        if (ui.MenuItem("Undo", "Ctrl+Z", false, can_undo)) {
            Undo();
        }
        if (ui.MenuItem("Redo", "Ctrl+Y", false, can_redo)) {
            Redo();
        }
        ui.Separator();
        if (ui.MenuItem("Duplicate Selection", "Ctrl+D",
                        false, !selected_entity_id_.empty())) {
            DuplicateSelectedEntity();
        }
        if (ui.MenuItem("Delete Selection", "Delete",
                        false, !selected_entity_id_.empty())) {
            DeleteSelectedEntity();
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Create")) {
        auto create_procedural_mesh =
            [this](std::string command_name, std::string entity_name,
                   std::string mesh_name, Vec4 base_color) {
                ApplyDocumentEdit(
                    std::move(command_name),
                    [this, entity_name = std::move(entity_name),
                     mesh_name = std::move(mesh_name), base_color]() {
                        EditorEntity& entity =
                            document_.CreateEntity(entity_name);
                        entity.has_mesh = true;
                        entity.mesh.kind = "procedural";
                        entity.mesh.name = mesh_name;
                        entity.mesh.base_color = base_color;
                        selected_entity_id_ = entity.id;
                        document_.SetDirty(true);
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
                        ApplyDefaultLight(entity, type);
                        selected_entity_id_ = entity.id;
                        document_.SetDirty(true);
                        return true;
                    });
            };

        if (ui.MenuItem("Empty Entity")) {
            ApplyDocumentEdit(
                "Create Empty Entity",
                [this]() {
                    EditorEntity& entity =
                        document_.CreateEntity("Empty Entity");
                    selected_entity_id_ = entity.id;
                    return true;
                });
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
                    entity.has_camera = true;
                    entity.transform.position = Vec3(0.0f, 2.2f, 6.0f);
                    selected_entity_id_ = entity.id;
                    document_.SetDirty(true);
                    return true;
                });
        }
        ui.EndMenu();
    }

    if (ui.BeginMenu("Assets")) {
        if (ui.MenuItem("Refresh Assets")) {
            RefreshAssets();
        }
        if (ui.MenuItem("Asset Browser", {}, show_asset_browser_)) {
            show_asset_browser_ = !show_asset_browser_;
        }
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
        ui.Text("M2 document-backed scene editing");
        ui.EndMenu();
    }

    ui.EndMainMenuBar();
}

void EditorApp::DrawHierarchyPanel(ToolUI& ui) {
    ui.SetNextWindowPosition(12.0f, 34.0f);
    ui.SetNextWindowSize(280.0f, 430.0f);
    if (ui.BeginWindow("Hierarchy")) {
        ui.TextFormat("Scene: %s", document_.GetName().c_str());
        ui.Text(document_.IsDirty() ? "Unsaved changes" : "Saved");
        ui.Separator();
        if (ui.Selectable("Scene Root", selected_entity_id_.empty())) {
            selected_entity_id_.clear();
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
    if (ui.BeginDragDropSource(kEditorEntityPayloadType, entity.id)) {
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

void EditorApp::AcceptHierarchyEntityDrop(
    ToolUI& ui, EditorEntityId new_parent_id) {
    if (!ui.BeginDragDropTarget()) {
        return;
    }

    std::string dropped_id;
    if (ui.AcceptDragDropPayload(kEditorEntityPayloadType, &dropped_id)) {
        ApplyDocumentEdit(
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
            });
    }
    ui.EndDragDropTarget();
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
        std::string name = selected_entity->name;
        if (ui.InputText("Name", &name)) {
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Rename Entity",
                [this, id, name]() {
                    return document_.SetEntityName(id, name);
                });
        }

        bool visible = selected_entity->visible;
        if (ui.Checkbox("Visible", &visible)) {
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Set Entity Visibility",
                [this, id, visible]() {
                    return document_.SetEntityVisible(id, visible);
                });
        }

        std::string parent_id = selected_entity->parent_id;
        if (ui.InputText("Parent Id", &parent_id)) {
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Reparent Entity",
                [this, id, parent_id]() {
                    return document_.SetEntityParent(id, parent_id);
                });
        }

        ui.Separator();
        ui.Text("Transform");
        EditorTransformData transform = selected_entity->transform;
        Vec3 position = transform.position;
        Vec3 rotation = transform.rotation;
        Vec3 scale = transform.scale;
        if (ui.InputFloat3("Position", &position)) {
            transform.position = position;
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Set Position",
                [this, id, transform]() {
                    return document_.SetEntityTransform(id, transform);
                });
        }
        if (ui.InputFloat3("Rotation", &rotation)) {
            transform.rotation = rotation;
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Set Rotation",
                [this, id, transform]() {
                    return document_.SetEntityTransform(id, transform);
                });
        }
        if (ui.InputFloat3("Scale", &scale)) {
            transform.scale = scale;
            const EditorEntityId id = selected_entity->id;
            ApplyDocumentEdit(
                "Set Scale",
                [this, id, transform]() {
                    return document_.SetEntityTransform(id, transform);
                });
        }

        ui.Separator();
        if (selected_entity->has_mesh) {
            ui.Text("MeshRenderer");
            ui.TextFormat("Kind: %s", selected_entity->mesh.kind.c_str());
            if (selected_entity->mesh.kind == "gltf") {
                ui.TextFormat("Asset: %s",
                              selected_entity->mesh.path.c_str());
                bool override_material =
                    selected_entity->mesh.override_material;
                if (ui.Checkbox("Override Material", &override_material)) {
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set glTF Material Override",
                        [this, id, override_material]() {
                            EditorEntity* entity = document_.FindEntity(id);
                            if (!entity || !entity->has_mesh ||
                                entity->mesh.kind != "gltf") {
                                return false;
                            }
                            entity->mesh.override_material =
                                override_material;
                            document_.SetDirty(true);
                            return true;
                        });
                }
                if (selected_entity->mesh.override_material) {
                    Vec4 color = selected_entity->mesh.base_color;
                    if (ui.ColorEdit4("Base Color", &color)) {
                        const EditorEntityId id = selected_entity->id;
                        ApplyDocumentEdit(
                            "Set glTF Base Color",
                            [this, id, color]() {
                                EditorEntity* entity =
                                    document_.FindEntity(id);
                                if (!entity || !entity->has_mesh ||
                                    entity->mesh.kind != "gltf") {
                                    return false;
                                }
                                entity->mesh.base_color = color;
                                document_.SetDirty(true);
                                return true;
                            });
                    }
                    float roughness = selected_entity->mesh.roughness;
                    if (ui.InputFloat(
                            "Roughness", &roughness, 0.05f, 0.1f)) {
                        roughness = std::clamp(roughness, 0.04f, 1.0f);
                        const EditorEntityId id = selected_entity->id;
                        ApplyDocumentEdit(
                            "Set glTF Roughness",
                            [this, id, roughness]() {
                                EditorEntity* entity =
                                    document_.FindEntity(id);
                                if (!entity || !entity->has_mesh ||
                                    entity->mesh.kind != "gltf") {
                                    return false;
                                }
                                entity->mesh.roughness = roughness;
                                document_.SetDirty(true);
                                return true;
                            });
                    }
                    float metallic = selected_entity->mesh.metallic;
                    if (ui.InputFloat(
                            "Metallic", &metallic, 0.05f, 0.1f)) {
                        metallic = std::clamp(metallic, 0.0f, 1.0f);
                        const EditorEntityId id = selected_entity->id;
                        ApplyDocumentEdit(
                            "Set glTF Metallic",
                            [this, id, metallic]() {
                                EditorEntity* entity =
                                    document_.FindEntity(id);
                                if (!entity || !entity->has_mesh ||
                                    entity->mesh.kind != "gltf") {
                                    return false;
                                }
                                entity->mesh.metallic = metallic;
                                document_.SetDirty(true);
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
                        const EditorEntityId id = selected_entity->id;
                        ApplyDocumentEdit(
                            "Clear Albedo Texture",
                            [this, id]() {
                                EditorEntity* entity =
                                    document_.FindEntity(id);
                                if (!entity || !entity->has_mesh ||
                                    entity->mesh.kind != "procedural") {
                                    return false;
                                }
                                entity->mesh.albedo_texture_path.clear();
                                document_.SetDirty(true);
                                return true;
                            });
                    }
                }
                Vec4 color = selected_entity->mesh.base_color;
                if (ui.ColorEdit4("Base Color", &color)) {
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Base Color",
                        [this, id, color]() {
                            EditorEntity* entity = document_.FindEntity(id);
                            if (!entity || !entity->has_mesh) {
                                return false;
                            }
                            entity->mesh.base_color = color;
                            document_.SetDirty(true);
                            return true;
                        });
                }
                float roughness = selected_entity->mesh.roughness;
                if (ui.InputFloat("Roughness", &roughness, 0.05f, 0.1f)) {
                    roughness = std::clamp(roughness, 0.04f, 1.0f);
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Roughness",
                        [this, id, roughness]() {
                            EditorEntity* entity = document_.FindEntity(id);
                            if (!entity || !entity->has_mesh) {
                                return false;
                            }
                            entity->mesh.roughness = roughness;
                            document_.SetDirty(true);
                            return true;
                        });
                }
                float metallic = selected_entity->mesh.metallic;
                if (ui.InputFloat("Metallic", &metallic, 0.05f, 0.1f)) {
                    metallic = std::clamp(metallic, 0.0f, 1.0f);
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Metallic",
                        [this, id, metallic]() {
                            EditorEntity* entity = document_.FindEntity(id);
                            if (!entity || !entity->has_mesh) {
                                return false;
                            }
                            entity->mesh.metallic = metallic;
                            document_.SetDirty(true);
                            return true;
                        });
                }
            }
        }
        if (!selected_entity->has_physics_body &&
            selected_entity->has_mesh &&
            selected_entity->mesh.kind == "procedural") {
            if (ui.Button("Add Physics Body")) {
                const EditorEntityId id = selected_entity->id;
                const EditorPhysicsBodyComponentData body =
                    MakeDefaultPhysicsBody(*selected_entity);
                ApplyDocumentEdit(
                    "Add Physics Body",
                    [this, id, body]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || entity->has_physics_body) {
                            return false;
                        }
                        entity->has_physics_body = true;
                        entity->physics_body = body;
                        document_.SetDirty(true);
                        return true;
                    });
            }
        }
        if (selected_entity->has_physics_body) {
            ui.Text("PhysicsBody");
            const EditorEntityId id = selected_entity->id;
            auto apply_physics_body_edit =
                [this, id](std::string name, auto edit) {
                    ApplyDocumentEdit(
                        std::move(name),
                        [this, id, edit]() {
                            EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_physics_body) {
                                return false;
                            }
                            edit(entity->physics_body);
                            document_.SetDirty(true);
                            return true;
                        });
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
                if (ui.InputFloat3("Half Extents", &half_extents)) {
                    half_extents = Max(half_extents, Vec3(0.001f));
                    apply_physics_body_edit(
                        "Set Physics Half Extents",
                        [half_extents](
                            EditorPhysicsBodyComponentData& body) {
                            body.half_extents = half_extents;
                        });
                }
            } else {
                float radius = selected_entity->physics_body.radius;
                if (ui.InputFloat("Radius", &radius, 0.01f, 0.1f)) {
                    radius = std::max(0.001f, radius);
                    apply_physics_body_edit(
                        "Set Physics Radius",
                        [radius](EditorPhysicsBodyComponentData& body) {
                            body.radius = radius;
                        });
                }
                if (selected_entity->physics_body.shape_type !=
                    PhysicsShapeType::Sphere) {
                    float half_height =
                        selected_entity->physics_body.half_height;
                    if (ui.InputFloat(
                            "Half Height", &half_height, 0.01f, 0.1f)) {
                        half_height = std::max(0.001f, half_height);
                        apply_physics_body_edit(
                            "Set Physics Half Height",
                            [half_height](
                                EditorPhysicsBodyComponentData& body) {
                                body.half_height = half_height;
                            });
                    }
                }
            }

            float mass = selected_entity->physics_body.mass;
            if (ui.InputFloat("Mass", &mass, 0.1f, 1.0f)) {
                mass = std::max(0.0f, mass);
                apply_physics_body_edit(
                    "Set Physics Mass",
                    [mass](EditorPhysicsBodyComponentData& body) {
                        body.mass = mass;
                    });
            }
            float friction = selected_entity->physics_body.friction;
            if (ui.InputFloat("Friction", &friction, 0.05f, 0.1f)) {
                friction = std::max(0.0f, friction);
                apply_physics_body_edit(
                    "Set Physics Friction",
                    [friction](EditorPhysicsBodyComponentData& body) {
                        body.friction = friction;
                    });
            }
            float restitution = selected_entity->physics_body.restitution;
            if (ui.InputFloat(
                    "Restitution", &restitution, 0.05f, 0.1f)) {
                restitution = std::max(0.0f, restitution);
                apply_physics_body_edit(
                    "Set Physics Restitution",
                    [restitution](EditorPhysicsBodyComponentData& body) {
                        body.restitution = restitution;
                    });
            }
            float gravity_factor =
                selected_entity->physics_body.gravity_factor;
            if (ui.InputFloat(
                    "Gravity Factor", &gravity_factor, 0.05f, 0.1f)) {
                apply_physics_body_edit(
                    "Set Physics Gravity Factor",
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
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_physics_body) {
                            return false;
                        }
                        entity->has_physics_body = false;
                        document_.SetDirty(true);
                        return true;
                    });
            }
        }
        if (selected_entity->has_camera) {
            ui.Text("CameraComponent");
            float fov_degrees = glm::degrees(selected_entity->camera.fov);
            if (ui.InputFloat("FOV", &fov_degrees, 1.0f, 5.0f)) {
                const EditorEntityId id = selected_entity->id;
                const float fov =
                    Radians(std::clamp(fov_degrees, 1.0f, 170.0f));
                ApplyDocumentEdit(
                    "Set Camera FOV",
                    [this, id, fov]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_camera) {
                            return false;
                        }
                        entity->camera.fov = fov;
                        document_.SetDirty(true);
                        return true;
                    });
            }
            float near_plane = selected_entity->camera.near_plane;
            if (ui.InputFloat("Near Plane", &near_plane, 0.01f, 0.1f)) {
                near_plane = std::clamp(
                    near_plane, 0.001f,
                    std::max(
                        0.001f,
                        selected_entity->camera.far_plane - 0.001f));
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Set Camera Near Plane",
                    [this, id, near_plane]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_camera) {
                            return false;
                        }
                        entity->camera.near_plane = near_plane;
                        document_.SetDirty(true);
                        return true;
                    });
            }
            float far_plane = selected_entity->camera.far_plane;
            if (ui.InputFloat("Far Plane", &far_plane, 1.0f, 10.0f)) {
                far_plane = std::max(
                    far_plane, selected_entity->camera.near_plane + 0.001f);
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Set Camera Far Plane",
                    [this, id, far_plane]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_camera) {
                            return false;
                        }
                        entity->camera.far_plane = far_plane;
                        document_.SetDirty(true);
                        return true;
                    });
            }
            const bool is_scene_camera =
                document_.GetActiveCameraId() == selected_entity->id;
            ui.TextFormat(
                "Scene Camera: %s", is_scene_camera ? "active" : "no");
            if (!is_scene_camera) {
                if (ui.Button("Set As Scene Camera")) {
                    const EditorEntityId id = selected_entity->id;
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
            if (previewing_this_scene_camera) {
                ui.Text(
                    "Disable Preview Scene Camera before matching this camera");
            } else if (ui.Button("Match To Viewport Camera")) {
                MatchCameraEntityToViewportCamera(selected_entity->id);
            }
        }
        if (selected_entity->has_light) {
            ui.Text("LightComponent");
            int type_index = LightTypeToIndex(selected_entity->light.type);
            if (ui.Combo("Type", &type_index, kLightTypeLabels)) {
                const EditorEntityId id = selected_entity->id;
                const EditorLightType type = LightTypeFromIndex(type_index);
                ApplyDocumentEdit(
                    "Set Light Type",
                    [this, id, type]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_light) {
                            return false;
                        }
                        entity->light.type = type;
                        if (LightUsesPosition(type)) {
                            entity->light.position =
                                GetEditorWorldPosition(document_, *entity);
                        }
                        document_.SetDirty(true);
                        return true;
                    });
            }
            Vec3 color = selected_entity->light.color;
            if (ui.ColorEdit3("Light Color", &color)) {
                const EditorEntityId id = selected_entity->id;
                ApplyDocumentEdit(
                    "Set Light Color",
                    [this, id, color]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_light) {
                            return false;
                        }
                        entity->light.color = color;
                        document_.SetDirty(true);
                        return true;
                    });
            }
            float intensity = selected_entity->light.intensity;
            if (ui.InputFloat("Intensity", &intensity, 0.1f, 1.0f)) {
                const EditorEntityId id = selected_entity->id;
                intensity = std::max(0.0f, intensity);
                ApplyDocumentEdit(
                    "Set Light Intensity",
                    [this, id, intensity]() {
                        EditorEntity* entity = document_.FindEntity(id);
                        if (!entity || !entity->has_light) {
                            return false;
                        }
                        entity->light.intensity = intensity;
                        document_.SetDirty(true);
                        return true;
                    });
            }
            if (LightUsesPosition(selected_entity->light.type)) {
                Vec3 position =
                    GetEditorWorldPosition(document_, *selected_entity);
                if (ui.InputFloat3("Light Position", &position)) {
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Light Position",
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
                        });
                }
            }
            if (LightUsesDirection(selected_entity->light.type)) {
                Vec3 direction = selected_entity->light.direction;
                if (ui.InputFloat3("Light Direction", &direction)) {
                    direction = NormalizeOrDefault(
                        direction, Vec3(0.0f, -1.0f, 0.0f));
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Light Direction",
                        [this, id, direction]() {
                            EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_light) {
                                return false;
                            }
                            entity->light.direction = direction;
                            document_.SetDirty(true);
                            return true;
                        });
                }
            }
            if (LightUsesRange(selected_entity->light.type)) {
                float range = selected_entity->light.range;
                if (ui.InputFloat("Range", &range, 0.1f, 1.0f)) {
                    range = std::max(0.0f, range);
                    const EditorEntityId id = selected_entity->id;
                    ApplyDocumentEdit(
                        "Set Light Range",
                        [this, id, range]() {
                            EditorEntity* entity =
                                document_.FindEntity(id);
                            if (!entity || !entity->has_light) {
                                return false;
                            }
                            entity->light.range = range;
                            document_.SetDirty(true);
                            return true;
                        });
                }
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
        viewport_window_focused_ = ui.IsWindowFocused();
        ui.Text("Scene preview");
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
        if (ui.Checkbox("Physics Preview", &physics_preview)) {
            physics_preview_enabled_ = physics_preview;
            RebuildRuntimeScene();
            AddLog("Info", physics_preview_enabled_ ?
                "Physics preview enabled" : "Physics preview disabled");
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
            if (ui.InputFloat("IBL Intensity", &intensity, 0.05f, 0.25f)) {
                intensity = std::max(0.0f, intensity);
                EditorEnvironmentData updated = environment;
                updated.intensity = intensity;
                ApplyDocumentEdit(
                    "Set Environment Intensity",
                    [this, updated]() {
                        document_.SetEnvironment(updated);
                        return true;
                    });
            }
            bool show_skybox = environment.show_skybox;
            if (ui.Checkbox("Show Skybox", &show_skybox)) {
                EditorEnvironmentData updated = environment;
                updated.show_skybox = show_skybox;
                ApplyDocumentEdit(
                    "Set Environment Skybox",
                    [this, updated]() {
                        document_.SetEnvironment(updated);
                        return true;
                    });
            }
            if (ui.Button("Clear Environment")) {
                ClearEnvironment();
            }
        }

        std::string dropped_asset_path;
        if (ui.BeginWindowDragDropTarget()) {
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
        ui.TextFormat("Project: %s", project_name_.c_str());
        ui.TextFormat("Project file: %s",
                      EditorProjectFilePath(project_root_).string().c_str());
        ui.TextFormat("Asset root: %s", asset_root_.string().c_str());
        ui.TextFormat("Dirty: %s", document_.IsDirty() ? "yes" : "no");
        ui.InputText("Project Root", &project_root_input_);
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

        ui.InputText("Scene Path", &scene_path_input_);
        std::filesystem::path scene_path{scene_path_input_};
        if (scene_path.is_relative()) {
            scene_path = project_root_ / scene_path;
        }
        scene_path = scene_path.lexically_normal();
        if (ui.Button("Save Scene As")) {
            SaveSceneAs(scene_path);
        }
        ui.SameLine();
        if (ui.Button("Load Scene Path")) {
            RequestProjectAction(
                ProjectAction::LoadScene, {}, scene_path);
        }

        if (project_action_guard_.HasPendingAction()) {
            ui.Separator();
            const ProjectActionRequest& pending =
                project_action_guard_.GetPendingAction();
            const std::string pending_label(ProjectActionLabel(pending.action));
            ui.TextFormat("Unsaved changes before %s",
                          pending_label.c_str());
            if (ui.Button("Save First")) {
                ConfirmPendingProjectAction(true);
            }
            ui.SameLine();
            if (ui.Button("Discard")) {
                ConfirmPendingProjectAction(false);
            }
            ui.SameLine();
            if (ui.Button("Cancel")) {
                project_action_guard_.Cancel();
                SetProjectStatus("Info", "Canceled project action");
            }
        }

        if (!project_status_message_.empty()) {
            ui.Separator();
            ui.TextFormat("Status [%s]: %s", project_status_level_.c_str(),
                          project_status_message_.c_str());
        }

        if (!recent_projects_.empty()) {
            ui.Separator();
            ui.Text("Recent Projects");
            for (size_t index = 0; index < recent_projects_.size();
                 ++index) {
                ui.TextFormat("%zu: %s", index + 1,
                              recent_projects_[index].c_str());
                const std::string button =
                    "Open Recent " + std::to_string(index + 1);
                if (ui.Button(button)) {
                    RequestProjectAction(
                        ProjectAction::OpenProject,
                        NormalizeUserPath(recent_projects_[index]));
                }
            }
        }
    }
    ui.EndWindow();
}

void EditorApp::DrawAssetBrowserPanel(ToolUI& ui) {
    const float display_width = std::max(1.0f, ui.GetDisplayWidth());
    const float display_height = std::max(1.0f, ui.GetDisplayHeight());
    ui.SetNextWindowPosition(12.0f, std::max(476.0f, display_height - 274.0f));
    ui.SetNextWindowSize(std::max(360.0f, display_width - 676.0f), 260.0f);
    if (ui.BeginWindow("Asset Browser")) {
        ui.TextFormat("Root: %s", asset_root_.string().c_str());
        if (ui.Button("Refresh")) {
            RefreshAssets();
        }
        ui.SameLine();
        ui.TextFormat("%llu assets",
                      static_cast<unsigned long long>(
                          asset_database_.GetAssets().size()));
        const std::vector<EditorAssetReference> scene_asset_references =
            CollectDocumentAssetReferences(document_, asset_root_);
        const size_t missing_reference_count =
            CountMissingAssetReferences(scene_asset_references);
        ui.InputText("Search", &asset_search_text_);
        ui.Separator();
        ui.Text("Folders");
        if (ui.Selectable("All Assets", selected_asset_directory_.empty())) {
            selected_asset_directory_.clear();
        }
        DrawAssetDirectoryTree(ui, {});
        ui.Separator();
        if (!selected_asset_directory_.empty()) {
            ui.TextFormat("Folder: %s", selected_asset_directory_.c_str());
        }

        const std::vector<const EditorAssetRecord*> assets =
            asset_database_.Filter(
                asset_search_text_, EditorAssetType::Unknown,
                selected_asset_directory_);
        if (assets.empty()) {
            ui.Text("No supported assets found");
        }
        for (const EditorAssetRecord* asset : assets) {
            if (!asset) {
                continue;
            }
            const bool selected =
                selected_asset_path_ == asset->relative_path;
            const std::string label =
                "[" + AssetDatabase::TypeName(asset->type) + "] " +
                asset->relative_path;
            if (ui.Selectable(label, selected)) {
                selected_asset_path_ = asset->relative_path;
            }
            if (ui.BeginDragDropSource(kEditorAssetPayloadType,
                                       asset->relative_path)) {
                ui.TextFormat("%s", label.c_str());
                ui.EndDragDropSource();
            }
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
            if (selected_it->type == EditorAssetType::GLTF) {
                if (ui.Button("Create glTF Entity")) {
                    CreateEntityFromAsset(*selected_it);
                }
            } else if (selected_it->type == EditorAssetType::Texture) {
                if (ui.Button("Apply Texture to Selection")) {
                    ApplyTextureAssetToSelection(*selected_it);
                }
            } else if (selected_it->type == EditorAssetType::Environment) {
                if (ui.Button("Apply Environment")) {
                    ApplyEnvironmentAsset(*selected_it);
                }
            } else if (selected_it->type == EditorAssetType::Scene) {
                if (ui.Button("Load Scene Asset")) {
                    RequestProjectAction(ProjectAction::LoadScene, {},
                                         selected_it->absolute_path);
                }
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
                ui.TextFormat("Usage: %s",
                              selected_reference_it->usage_label.c_str());
                ui.TextFormat("Source: %s",
                              selected_reference_it->source_label.c_str());
                ui.TextFormat(
                    "Absolute: %s",
                    selected_reference_it->absolute_path.string().c_str());
            }
        }

        ui.Separator();
        ui.TextFormat(
            "Scene References: %llu (%llu missing)",
            static_cast<unsigned long long>(scene_asset_references.size()),
            static_cast<unsigned long long>(missing_reference_count));
        if (scene_asset_references.empty()) {
            ui.Text("No scene asset references");
        }
        for (const EditorAssetReference& reference : scene_asset_references) {
            const bool selected =
                selected_asset_path_ == reference.relative_path;
            const std::string label =
                "[" + AssetReferenceStatus(reference) + "] " +
                "[" + AssetDatabase::TypeName(reference.type) + "] " +
                reference.relative_path;
            if (ui.Selectable(label, selected)) {
                selected_asset_path_ = reference.relative_path;
            }
            ui.TextFormat("  %s: %s",
                          reference.usage_label.c_str(),
                          reference.source_label.c_str());
        }
    }
    ui.EndWindow();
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
        for (const LogEntry& entry : log_entries_) {
            ui.TextFormat("[%s] %s", entry.level.c_str(),
                          entry.message.c_str());
        }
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

void EditorApp::CreateEntityFromAsset(const EditorAssetRecord& asset) {
    if (asset.type != EditorAssetType::GLTF) {
        AddLog("Info", "Only glTF entity creation is implemented");
        return;
    }

    ApplyDocumentEdit(
        "Create glTF Entity",
        [this, asset]() {
            EditorEntity& entity =
                document_.CreateEntity(asset.filename);
            entity.has_mesh = true;
            entity.mesh.kind = "gltf";
            entity.mesh.name = asset.filename;
            entity.mesh.path = asset.relative_path;
            selected_entity_id_ = entity.id;
            document_.SetDirty(true);
            return true;
        });
    AddLog("Info", "Created glTF entity: " + asset.relative_path);
}

void EditorApp::ApplyTextureAssetToSelection(
    const EditorAssetRecord& asset) {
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
            EditorEntity* entity = document_.FindEntity(id);
            if (!entity || !entity->has_mesh ||
                entity->mesh.kind != "procedural") {
                return false;
            }
            entity->mesh.albedo_texture_path = asset.relative_path;
            document_.SetDirty(true);
            return true;
        });
    AddLog("Info", "Applied texture: " + asset.relative_path);
}

void EditorApp::ApplyEnvironmentAsset(const EditorAssetRecord& asset) {
    if (asset.type != EditorAssetType::Environment) {
        AddLog("Info", "Only environment assets can be applied to scene IBL");
        return;
    }

    ApplyDocumentEdit(
        "Apply Environment",
        [this, asset]() {
            EditorEnvironmentData environment = document_.GetEnvironment();
            environment.enabled = true;
            environment.path = asset.relative_path;
            environment.intensity = std::max(0.0f, environment.intensity);
            environment.cube_face_size =
                std::max<uint32_t>(16, environment.cube_face_size);
            document_.SetEnvironment(environment);
            return true;
        });
    AddLog("Info", "Applied environment: " + asset.relative_path);
}

void EditorApp::ClearEnvironment() {
    ApplyDocumentEdit(
        "Clear Environment",
        [this]() {
            document_.SetEnvironment(EditorEnvironmentData{});
            return true;
        });
    AddLog("Info", "Cleared environment");
}

void EditorApp::DropAssetOnViewport(std::string_view asset_path) {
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

    selected_asset_path_ = asset_it->relative_path;
    switch (asset_it->type) {
        case EditorAssetType::GLTF:
            CreateEntityFromAsset(*asset_it);
            break;
        case EditorAssetType::Texture:
            ApplyTextureAssetToSelection(*asset_it);
            break;
        case EditorAssetType::Environment:
            ApplyEnvironmentAsset(*asset_it);
            break;
        case EditorAssetType::Scene:
            RequestProjectAction(ProjectAction::LoadScene, {},
                                 asset_it->absolute_path);
            break;
        default:
            AddLog("Info", "Viewport drop is not implemented for asset: " +
                asset_it->relative_path);
            break;
    }
}

void EditorApp::SetProjectStatus(std::string level, std::string message) {
    project_status_level_ = level;
    project_status_message_ = message;
    AddLog(std::move(level), std::move(message));
}

void EditorApp::AddLog(std::string level, std::string message) {
    log_entries_.push_back(LogEntry{
        .level = std::move(level),
        .message = std::move(message),
    });
    if (log_entries_.size() > 256) {
        log_entries_.erase(log_entries_.begin());
    }
}

std::filesystem::path EditorApp::ShaderPath(
    const std::string& shader_name) const {
    return executable_dir_ / "shaders" / shader_name;
}

}  // namespace leisure::editor
