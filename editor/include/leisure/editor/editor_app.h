#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/editor/asset_database.h>
#include <leisure/editor/editor_camera_visualization.h>
#include <leisure/editor/editor_command.h>
#include <leisure/editor/editor_document.h>
#include <leisure/editor/editor_gizmo.h>
#include <leisure/editor/editor_light_visualization.h>
#include <leisure/editor/editor_project.h>
#include <leisure/editor/project_action_guard.h>
#include <leisure/editor/scene_runtime_bridge.h>
#include <leisure/editor/scene_serializer.h>
#include <leisure/render/handles.h>
#include <leisure/scene/node.h>

namespace leisure::editor {

class EditorApp {
public:
    int Run(int argc, char** argv);

private:
    struct LogEntry {
        std::string level;
        std::string message;
    };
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
    void ApplyDocumentEdit(std::string name,
                           const std::function<bool()>& edit);
    bool EnsureViewportRenderTargets(uint32_t width, uint32_t height);
    void CleanupViewportRenderTargets();
    void AddViewportRenderGraphPass(RenderGraph& graph,
                                    const RenderFrameData& frame_data);
    void HandleEditorCameraInput(float delta_time);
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
    bool BuildLightScreenOverlay(
        const EditorEntity& entity,
        std::array<EditorLightOverlayScreenLine,
                   kEditorLightOverlayLineCount>* lines,
        Vec2* origin_screen,
        bool* origin_visible) const;
    void FinishTranslateGizmoDrag();
    EditorEntityId PickViewportCameraGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportLightGizmo(
        const Vec2& mouse_position) const;
    EditorEntityId PickViewportEntity(const Vec2& viewport_uv,
                                      const Vec2& mouse_position) const;
    void HandleEditorShortcuts();
    void DuplicateSelectedEntity();
    void DeleteSelectedEntity();
    bool Undo();
    bool Redo();
    EditorStateSnapshot MakeSnapshot() const;

    void DrawToolUI(ToolUI& ui);
    void DrawMainMenu(ToolUI& ui);
    void DrawHierarchyPanel(ToolUI& ui);
    void DrawHierarchyEntity(ToolUI& ui, const EditorEntity& entity);
    void AcceptHierarchyEntityDrop(ToolUI& ui,
                                   EditorEntityId new_parent_id);
    void DrawInspectorPanel(ToolUI& ui);
    void DrawViewportPanel(ToolUI& ui);
    void DrawCameraFrustums(ToolUI& ui) const;
    void DrawLightOverlays(ToolUI& ui) const;
    void DrawTranslateGizmo(ToolUI& ui) const;
    void DrawProjectPanel(ToolUI& ui);
    void DrawAssetBrowserPanel(ToolUI& ui);
    void DrawAssetDirectoryTree(ToolUI& ui, std::string_view parent);
    void DrawConsolePanel(ToolUI& ui);
    void DrawPerformancePanel(ToolUI& ui);
    void RefreshAssets();
    void CreateEntityFromAsset(const EditorAssetRecord& asset);
    void ApplyTextureAssetToSelection(const EditorAssetRecord& asset);
    void ApplyEnvironmentAsset(const EditorAssetRecord& asset);
    void ClearEnvironment();
    void DropAssetOnViewport(std::string_view asset_path);

    void SetProjectStatus(std::string level, std::string message);
    void AddLog(std::string level, std::string message);
    std::filesystem::path ShaderPath(const std::string& shader_name) const;

    Engine engine_;
    std::filesystem::path executable_dir_;
    std::filesystem::path project_root_;
    std::filesystem::path asset_root_;
    std::filesystem::path current_scene_path_;
    Camera editor_camera_;
    CameraController editor_camera_controller_;
    EditorDocument document_;
    EditorCommandStack command_stack_;
    SceneRuntimeBridge runtime_bridge_;
    EditorProject project_;
    ProjectSerializer project_serializer_;
    SceneSerializer scene_serializer_;
    AssetDatabase asset_database_;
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
    Vec2 viewport_image_min_ = Vec2(0.0f);
    Vec2 viewport_image_max_ = Vec2(0.0f);
    Vec2 viewport_mouse_position_ = Vec2(0.0f);
    Vec2 viewport_mouse_uv_ = Vec2(0.0f);
    ProjectActionGuard project_action_guard_;
    std::string project_root_input_;
    std::string scene_path_input_;
    std::string asset_search_text_;
    std::string selected_asset_directory_;
    std::string selected_asset_path_;
    std::string project_status_level_ = "Info";
    std::string project_status_message_ = "Ready";
    std::vector<std::string> recent_projects_;
    std::vector<LogEntry> log_entries_;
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
