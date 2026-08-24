#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/editor/asset_database.h>
#include <leisure/editor/asset_import_settings.h>
#include <leisure/editor/asset_manifest.h>
#include <leisure/editor/asset_preview.h>
#include <leisure/editor/asset_reference.h>
#include <leisure/editor/editor_camera_visualization.h>
#include <leisure/editor/editor_command.h>
#include <leisure/editor/editor_document.h>
#include <leisure/editor/editor_gizmo.h>
#include <leisure/editor/editor_light_visualization.h>
#include <leisure/editor/editor_log.h>
#include <leisure/editor/editor_play_session.h>
#include <leisure/editor/editor_project.h>
#include <leisure/editor/project_action_guard.h>
#include <leisure/editor/scene_runtime_bridge.h>
#include <leisure/editor/scene_serializer.h>
#include <leisure/render/handles.h>
#include <leisure/scene/node.h>

namespace leisure::editor {

class EditorApp : public Application {
public:
    int Run(int argc, char** argv);

private:
    void OnUpdate(Engine& engine, float delta_time) override;
    void OnToolUI(Engine& engine, ToolUI& ui) override;
    void OnRenderGraph(Engine& engine, RenderGraph& graph,
                       const RenderFrameData& frame_data) override;
    bool OnCloseRequest(Engine& engine) override;

    struct TranslateGizmoDragState {
        bool active = false;
        bool dragging = false;
        bool changed = false;
        EditorEntityId entity_id;
        EditorGizmoAxis axis = EditorGizmoAxis::None;
        Vec3 start_world_position = Vec3(0.0f);
        float start_axis_parameter = 0.0f;
        Vec2 start_mouse_position = Vec2(0.0f);
        EditorStateSnapshot before;
    };
    enum class CameraGizmoDragMode {
        Position,
        Aim,
    };
    struct CameraGizmoDragState {
        bool active = false;
        bool dragging = false;
        bool changed = false;
        CameraGizmoDragMode mode = CameraGizmoDragMode::Position;
        EditorEntityId entity_id;
        Vec3 start_world_position = Vec3(0.0f);
        Vec3 aim_origin_world_position = Vec3(0.0f);
        Vec3 aim_up_world_axis = Vec3(0.0f, 1.0f, 0.0f);
        Vec3 start_hit_offset = Vec3(0.0f);
        Vec2 start_mouse_position = Vec2(0.0f);
        EditorStateSnapshot before;
    };
    enum class LightGizmoDragMode {
        Position,
        Direction,
    };
    struct LightGizmoDragState {
        bool active = false;
        bool dragging = false;
        bool changed = false;
        LightGizmoDragMode mode = LightGizmoDragMode::Position;
        EditorEntityId entity_id;
        Vec3 start_world_position = Vec3(0.0f);
        Vec3 direction_origin_world_position = Vec3(0.0f);
        Vec3 start_hit_offset = Vec3(0.0f);
        Vec2 start_mouse_position = Vec2(0.0f);
        EditorStateSnapshot before;
    };
    struct AssetPreviewState {
        std::string relative_path;
        EditorAssetType type = EditorAssetType::Unknown;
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
        std::string material_albedo_preview_path;
        std::string material_albedo_preview_status;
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
        std::string shader_name;
        uint64_t shader_version = 0;
        uint32_t shader_pass_count = 0;
        uint32_t shader_keyword_count = 0;
        std::vector<std::string> shader_passes;
        uint32_t shader_push_constant_size = 0;
        uint32_t shader_property_count = 0;
        uint32_t shader_texture_count = 0;
        uint32_t shader_descriptor_count = 0;
        std::vector<EditorShaderPropertyPreview> shader_properties;
        std::vector<EditorShaderTexturePreview> shader_textures;
        std::vector<EditorShaderDescriptorPreview> shader_descriptors;
        bool material_dirty = false;
        std::string material_edit_status;
        bool attempted = false;
        std::string status;
    };
    struct AssetValidationState {
        std::string relative_path;
        EditorAssetType type = EditorAssetType::Unknown;
        bool attempted = false;
        bool success = false;
        std::string status;
        std::string detail;
    };

    bool Initialize(int argc, char** argv);
    bool CreateDefaultScene();
    bool RebuildRuntimeScene();
    bool SaveScene();
    bool LoadScene();
    bool SaveSceneAs(const std::filesystem::path& path);
    bool NewProject(const std::filesystem::path& root);
    bool OpenProject(const std::filesystem::path& root);
    bool ConfigureProjectRoot(const std::filesystem::path& root,
                              bool create_missing_directories);
    bool ConfigureProject(EditorProject project,
                          bool create_missing_directories);
    bool SaveProjectFile(bool log_success = false);
    void UpdateProjectInputs();
    std::filesystem::path EditorSettingsPath() const;
    void LoadEditorSettings();
    void SaveEditorSettings();
    void AddRecentProject(const std::filesystem::path& root);
    void RemoveRecentProject(const std::filesystem::path& root);
    void ClearRecentProjects();
    void RequestProjectAction(ProjectAction action,
                              std::filesystem::path root = {},
                              std::filesystem::path scene_path = {});
    void ExecuteProjectAction(const ProjectActionRequest& request);
    void ExecuteProjectAction(ProjectAction action,
                              const std::filesystem::path& root,
                              const std::filesystem::path& scene_path);
    void ConfirmPendingProjectAction(bool save_first);
    void ResetEditorCameraFromDocument();
    const EditorEntity* GetActiveSceneCameraEntity() const;
    bool ApplyCameraEntityToEditorCamera(const EditorEntity& entity);
    bool SyncEditorCameraToSceneCamera();
    void UseCameraEntityAsPreviewCamera(const EditorEntity& entity);
    bool MatchCameraEntityToViewportCamera(std::string_view id);
    bool FrameSelectedEntity();
    bool GetEntityMeshLocalBounds(const EditorEntity& entity,
                                  EditorLocalBounds* bounds) const;
    bool StartPlayMode();
    bool PausePlayMode();
    bool ResumePlayMode();
    bool StepPausedPlayMode();
    bool StopPlayMode();
    bool EnsureEditMode(std::string_view action);
    bool SyncRuntimeEntityBasics(const EditorEntityId& id);
    bool SyncRuntimeEntityParent(const EditorEntityId& id);
    bool SyncRuntimeEntityCamera(const EditorEntityId& id);
    bool SyncRuntimeEntityLight(const EditorEntityId& id);
    bool SyncRuntimeEntityMeshMaterial(const EditorEntityId& id);
    void ApplyEditorDocumentEdit(
        std::string name, const std::function<bool()>& edit);
    void ApplyEditorDocumentEdit(
        std::string name, std::string merge_key,
        const std::function<bool()>& edit);
    void ApplyDocumentEditWithRuntimeSync(
        std::string name, const std::function<bool()>& edit,
        const std::function<bool()>& sync_runtime);
    void ApplyDocumentEditWithRuntimeSync(
        std::string name, std::string merge_key,
        const std::function<bool()>& edit,
        const std::function<bool()>& sync_runtime);
    void ApplyDocumentEdit(std::string name,
                           const std::function<bool()>& edit);
    void ApplyDocumentEdit(std::string name,
                           const std::function<bool()>& edit,
                           EditorEntityId sync_basic_entity_id);
    bool EnsureViewportRenderTargets(uint32_t width, uint32_t height);
    void CleanupViewportRenderTargets();
    void AddViewportRenderGraphPass(RenderGraph& graph,
                                    const RenderFrameData& frame_data);
    void HandleEditorCameraInput(float delta_time);
    bool HandleCameraGizmoDragInput();
    bool HandleLightGizmoDragInput();
    bool HandleTranslateGizmoInput();
    bool BuildSelectedTranslateGizmo(EditorTranslateGizmoDesc* gizmo) const;
    bool BuildSelectedTranslateGizmoScreenSegments(
        std::array<EditorTranslateGizmoScreenSegment, 3>* segments,
        Vec2* origin_screen = nullptr) const;
    bool BuildCameraFrustumScreenOverlay(
        const EditorEntity& entity,
        std::array<EditorCameraFrustumScreenLine,
                   kEditorCameraFrustumLineCount>* lines,
        Vec2* origin_screen,
        bool* origin_visible) const;
    bool BuildCameraAimHandleWorldPosition(
        const EditorEntity& entity, Vec3* handle_world_position) const;
    bool BuildLightScreenOverlay(
        const EditorEntity& entity,
        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount>* lines,
        Vec2* origin_screen,
        bool* origin_visible) const;
    bool BuildLightDirectionHandleWorldPosition(
        const EditorEntity& entity, Vec3* handle_world_position) const;
    void FinishTranslateGizmoDrag();
    void FinishCameraGizmoDrag();
    void FinishLightGizmoDrag();
    EditorEntityId PickViewportCameraGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportCameraOriginGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportCameraAimGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportLightGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportLightOriginGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportLightDirectionGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportEntity(const Vec2& viewport_uv,
                                      const Vec2& mouse_position) const;
    void HandleEditorShortcuts();
    void CreateEmptyEntity(EditorEntityId parent_id = {});
    void DuplicateSelectedEntity();
    void DeleteSelectedEntity();
    bool Undo();
    bool Redo();
    EditorStateSnapshot MakeSnapshot() const;

    void DrawToolUI(ToolUI& ui);
    void DrawMainMenu(ToolUI& ui);
    void DrawOpenRecentProjectsMenu(ToolUI& ui, bool can_edit);
    void DrawHierarchyPanel(ToolUI& ui);
    void DrawHierarchyEntity(ToolUI& ui, const EditorEntity& entity);
    void DrawHierarchyContextMenu(ToolUI& ui,
                                  const EditorEntity* entity);
    void AcceptHierarchyEntityDrop(ToolUI& ui,
                                   EditorEntityId new_parent_id);
    void DrawInspectorPanel(ToolUI& ui);
    void DrawEntityMetadataEditor(ToolUI& ui,
                                  const EditorEntity& entity);
    void DrawViewportPanel(ToolUI& ui);
    void DrawCameraFrustums(ToolUI& ui) const;
    void DrawLightOverlays(ToolUI& ui) const;
    void DrawTranslateGizmo(ToolUI& ui) const;
    void DrawProjectPanel(ToolUI& ui);
    void DrawPendingProjectActionModal(ToolUI& ui);
    void DrawAssetBrowserPanel(ToolUI& ui);
    void DrawAssetDirectoryTree(ToolUI& ui, std::string_view parent);
    void DrawAssetImportSettings(ToolUI& ui,
                                 const EditorAssetRecord& asset,
                                 bool can_edit);
    void DrawSelectedAssetPreview(ToolUI& ui,
                                  const EditorAssetRecord& asset);
    void DrawSelectedGLTFAssetPreview(ToolUI& ui,
                                      const EditorAssetRecord& asset);
    void DrawSelectedMaterialAssetPreview(ToolUI& ui,
                                          const EditorAssetRecord& asset);
    void DrawSelectedSceneAssetPreview(ToolUI& ui,
                                       const EditorAssetRecord& asset);
    void DrawSelectedShaderAssetPreview(ToolUI& ui,
                                        const EditorAssetRecord& asset);
    void DrawSelectedAssetValidation(ToolUI& ui,
                                     const EditorAssetRecord& asset);
    void ResetAssetPreview();
    bool RestoreAssetPreviewFromCache(const EditorAssetRecord& asset,
                                      bool* success);
    void StoreAssetPreviewInCache(const EditorAssetRecord& asset,
                                  bool success);
    void ResetAssetValidation();
    bool EnsureSelectedImageAssetPreview(const EditorAssetRecord& asset);
    bool EnsureSelectedGLTFAssetPreview(const EditorAssetRecord& asset);
    bool EnsureSelectedMaterialAssetPreview(
        const EditorAssetRecord& asset);
    bool EnsureSelectedSceneAssetPreview(const EditorAssetRecord& asset);
    bool EnsureSelectedShaderAssetPreview(const EditorAssetRecord& asset);
    bool EnsureMaterialAlbedoTexturePreview();
    void ValidateSelectedAsset(const EditorAssetRecord& asset);
    bool HasDirtyMaterialAssetPreview() const;
    bool BlockDirtyMaterialAssetPreview(std::string_view action,
                                        bool show_project_panel);
    bool TrySelectAssetInBrowser(std::string_view relative_path,
                                 std::string_view action);
    void DrawConsolePanel(ToolUI& ui);
    void DrawPerformancePanel(ToolUI& ui);
    void RefreshAssets();
    bool TryRefreshAssets(std::string_view action);
    bool SaveAssetImportSettings(std::string_view action);
    void CreateMaterialAsset();
    void DuplicateMaterialAsset(const EditorAssetRecord& asset);
    void SelectAssetInBrowser(std::string_view relative_path);
    void CreateEntityFromAsset(const EditorAssetRecord& asset);
    void ApplyGLTFAssetToSelection(const EditorAssetRecord& asset);
    void ApplyTextureAssetToSelection(const EditorAssetRecord& asset);
    void CreateMaterialAssetFromTexture(const EditorAssetRecord& asset);
    void ApplyMaterialAssetToSelection(const EditorAssetRecord& asset);
    bool SaveSelectedMaterialAsset(const EditorAssetRecord& asset);
    void ReloadMaterialAssetSceneReferences(
        const EditorAssetRecord& asset);
    void SaveSelectedMeshMaterialAsAsset(const EditorEntityId& id);
    void ReloadMaterialAssetReference(const EditorEntityId& id);
    void ApplyEnvironmentAsset(const EditorAssetRecord& asset);
    void ClearAssetReference(const EditorAssetReference& reference);
    void ClearBrokenAssetReferences(
        const std::vector<EditorAssetReference>& references,
        EditorAssetReferenceFilter filter);
    void ClearEnvironment();
    void DropAssetOnViewport(std::string_view asset_path);

    void SetProjectStatus(std::string level, std::string message);
    void AddLog(std::string level, std::string message);
    Engine engine_;
    std::filesystem::path user_data_root_;
    std::filesystem::path project_root_;
    std::filesystem::path asset_root_;
    std::filesystem::path current_scene_path_;
    Camera editor_camera_;
    CameraController editor_camera_controller_;
    EditorDocument document_;
    EditorCommandStack command_stack_;
    EditorPlaySession play_session_;
    SceneRuntimeBridge runtime_bridge_;
    EditorProject project_;
    ProjectSerializer project_serializer_;
    SceneSerializer scene_serializer_;
    AssetDatabase asset_database_;
    EditorAssetImportSettingsCache asset_import_settings_;
    EditorAssetManifest asset_manifest_;
    EditorAssetDependencyGraph asset_dependency_graph_;
    EditorEntityId selected_entity_id_;
    TextureHandle viewport_color_target_ = INVALID_TEXTURE;
    TextureHandle viewport_depth_target_ = INVALID_TEXTURE;
    uint32_t viewport_render_width_ = 0;
    uint32_t viewport_render_height_ = 0;
    bool viewport_image_hovered_ = false;
    bool viewport_image_active_ = false;
    bool viewport_image_left_clicked_ = false;
    bool viewport_window_focused_ = false;
    bool viewport_camera_dragging_ = false;
    bool viewport_scene_camera_preview_enabled_ = false;
    bool physics_preview_enabled_ = false;
    EditorEntityId hovered_camera_gizmo_entity_id_;
    EditorEntityId hovered_light_gizmo_entity_id_;
    EditorGizmoAxis hovered_gizmo_axis_ = EditorGizmoAxis::None;
    EditorGizmoAxis active_gizmo_axis_ = EditorGizmoAxis::None;
    TranslateGizmoDragState translate_gizmo_drag_;
    CameraGizmoDragState camera_gizmo_drag_;
    LightGizmoDragState light_gizmo_drag_;
    Vec2 viewport_image_min_ = Vec2(0.0f);
    Vec2 viewport_image_max_ = Vec2(0.0f);
    Vec2 viewport_mouse_position_ = Vec2(0.0f);
    Vec2 viewport_mouse_uv_ = Vec2(0.0f);
    ProjectActionGuard project_action_guard_;
    std::string project_root_input_;
    std::string scene_path_input_;
    std::string metadata_new_key_;
    std::string metadata_new_value_;
    std::string asset_search_text_;
    std::string console_search_text_;
    std::string selected_asset_directory_;
    bool selected_asset_directory_recursive_ = true;
    std::string selected_asset_path_;
    AssetPreviewState asset_preview_;
    EditorAssetPreviewCache asset_preview_cache_;
    AssetValidationState asset_validation_;
    EditorAssetType asset_type_filter_ = EditorAssetType::Unknown;
    EditorAssetSortMode asset_sort_mode_ =
        EditorAssetSortMode::TypeThenPath;
    EditorAssetUsageFilter asset_usage_filter_ =
        EditorAssetUsageFilter::All;
    EditorAssetReferenceFilter asset_reference_filter_ =
        EditorAssetReferenceFilter::All;
    std::string project_status_level_ = "Info";
    std::string project_status_message_ = "Ready";
    std::vector<std::string> recent_projects_;
    EditorLogBuffer log_entries_;
    bool console_show_info_ = true;
    bool console_show_warn_ = true;
    bool console_show_error_ = true;
    bool show_hierarchy_ = true;
    bool show_inspector_ = true;
    bool show_viewport_ = true;
    bool show_project_panel_ = true;
    bool show_asset_browser_ = true;
    bool show_console_ = true;
    bool show_performance_ = true;
    std::string project_name_ = "Untitled";
};

}  // namespace leisure::editor
