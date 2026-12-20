#pragma once

#include <span>
#include <string>
#include <string_view>

#include <leisure/input/input_types.h>
#include <leisure/math/math.h>
#include <leisure/render/handles.h>

namespace leisure {

/** Condition controlling when pending window placement is applied. */
enum class ToolUICondition {
    Always,
    FirstUse,
};

/**
 * @brief Backend-independent immediate-mode tool UI interface.
 *
 * Applications build debug and development UI through this interface without
 * depending on the engine's active UI library. The Engine owns the UI backend
 * and invokes the registered tool UI callback once per frame.
 */
class ToolUI {
public:
    /** Destroys the active backend implementation. */
    virtual ~ToolUI() = default;

    /** Configures the next window and queries display/content dimensions. */
    virtual void SetNextWindowSize(
        float width, float height,
        ToolUICondition condition = ToolUICondition::FirstUse) = 0;
    virtual void SetNextWindowPosition(
        float x, float y,
        ToolUICondition condition = ToolUICondition::FirstUse) = 0;
    virtual float GetDisplayWidth() const = 0;
    virtual float GetDisplayHeight() const = 0;
    virtual float GetContentRegionAvailableWidth() const = 0;
    virtual float GetContentRegionAvailableHeight() const = 0;
    /** Begins/ends a tool window and queries its focus state. */
    virtual bool BeginWindow(std::string_view title) = 0;
    virtual void EndWindow() = 0;
    virtual bool IsWindowFocused() const = 0;
    /** Releases tool-window focus during a UI frame so scene navigation can resume. */
    virtual void ClearWindowFocus() = 0;

    /** Builds menu bars, menus, menu items, and popup windows. */
    virtual bool BeginMainMenuBar() = 0;
    virtual void EndMainMenuBar() = 0;
    virtual bool BeginMenu(std::string_view label, bool enabled = true) = 0;
    virtual void EndMenu() = 0;
    virtual bool MenuItem(std::string_view label,
                          std::string_view shortcut = {},
                          bool selected = false,
                          bool enabled = true) = 0;
    virtual bool BeginPopupContextItem(
        std::string_view popup_id = {}) = 0;
    virtual bool BeginPopupContextWindow(
        std::string_view popup_id = {}) = 0;
    virtual void OpenPopup(std::string_view popup_id) = 0;
    virtual bool BeginPopupModal(std::string_view popup_id) = 0;
    virtual void CloseCurrentPopup() = 0;
    virtual void EndPopup() = 0;

    /** Emits text, separators, layout helpers, and disabled scopes. */
    virtual void Text(std::string_view text) = 0;
    virtual void TextFormat(const char* format, ...) = 0;
    virtual void Separator() = 0;
    virtual void SameLine() = 0;
    virtual void BeginDisabled(bool disabled = true) = 0;
    virtual void EndDisabled() = 0;
    virtual void SetItemTooltip(std::string_view text) = 0;
    /** Builds editable scalar, vector, color, selection, and button widgets. */
    virtual bool Checkbox(std::string_view label, bool* value) = 0;
    virtual bool InputText(std::string_view label, std::string* value) = 0;
    virtual bool InputFloat(std::string_view label, float* value,
                            float step = 0.0f,
                            float step_fast = 0.0f,
                            std::string_view format = "%.3f") = 0;
    virtual bool InputFloat3(std::string_view label, Vec3* value,
                             std::string_view format = "%.3f") = 0;
    virtual bool DragFloat(std::string_view label, float* value,
                           float speed = 1.0f,
                           float minimum = 0.0f,
                           float maximum = 0.0f,
                           std::string_view format = "%.3f") = 0;
    virtual bool DragFloat3(std::string_view label, Vec3* value,
                            float speed = 1.0f,
                            float minimum = 0.0f,
                            float maximum = 0.0f,
                            std::string_view format = "%.3f") = 0;
    virtual bool InputInt(std::string_view label, int* value,
                          int step = 1,
                          int step_fast = 100) = 0;
    virtual bool SliderInt(std::string_view label, int* value,
                           int minimum, int maximum) = 0;
    virtual bool SliderFloat(std::string_view label, float* value,
                             float minimum, float maximum,
                             std::string_view format = "%.3f") = 0;
    virtual bool SliderAngle(std::string_view label, float* radians,
                             float minimum_degrees = -360.0f,
                             float maximum_degrees = 360.0f) = 0;
    virtual bool ColorEdit3(std::string_view label, Vec3* color) = 0;
    virtual bool ColorEdit4(std::string_view label, Vec4* color) = 0;
    virtual bool Combo(std::string_view label, int* selected_index,
                       std::span<const std::string_view> items) = 0;
    virtual bool Button(std::string_view label) = 0;
    virtual bool Selectable(std::string_view label,
                            bool selected = false) = 0;
    virtual bool CollapsingHeader(std::string_view label,
                                  bool default_open = false) = 0;
    virtual bool TreeNode(std::string_view label,
                          bool default_open = false) = 0;
    virtual void TreePop() = 0;
    /** Builds child regions and tables. */
    virtual bool BeginChild(std::string_view child_id,
                            float width, float height,
                            bool border = true) = 0;
    virtual void EndChild() = 0;
    virtual bool BeginTable(std::string_view table_id,
                            int column_count) = 0;
    virtual void TableSetupColumn(std::string_view label) = 0;
    virtual void TableHeadersRow() = 0;
    virtual void TableNextRow() = 0;
    virtual bool TableNextColumn() = 0;
    virtual void EndTable() = 0;
    /** Emits images, canvases, and canvas-space drawing primitives. */
    virtual bool Image(TextureHandle texture, float width, float height,
                       std::string_view item_id = {}) = 0;
    virtual bool Canvas(std::string_view item_id,
                        float width, float height) = 0;
    virtual void DrawLine(const Vec2& from, const Vec2& to,
                          const Vec4& color,
                          float thickness = 1.0f) = 0;
    virtual void DrawCircleFilled(const Vec2& center, float radius,
                                  const Vec4& color) = 0;
    /** Queries state and geometry of the most recently emitted item. */
    virtual bool IsItemHovered() const = 0;
    virtual bool IsItemActive() const = 0;
    virtual bool IsItemClicked(MouseButton button = MouseButton::Left)
        const = 0;
    virtual Vec2 GetItemRectMin() const = 0;
    virtual Vec2 GetItemRectMax() const = 0;
    virtual Vec2 GetMousePosition() const = 0;
    /** Creates and accepts backend-neutral drag/drop payloads. */
    virtual bool BeginDragDropSource(std::string_view payload_type,
                                     std::string_view payload) = 0;
    virtual void EndDragDropSource() = 0;
    virtual bool BeginDragDropTarget() = 0;
    virtual bool BeginWindowDragDropTarget() = 0;
    virtual bool AcceptDragDropPayload(std::string_view payload_type,
                                       std::string* payload) = 0;
    virtual void EndDragDropTarget() = 0;

    /** Returns whether ToolUI should suppress game keyboard/mouse actions. */
    virtual bool WantsKeyboardCapture() const = 0;
    virtual bool WantsMouseCapture() const = 0;
};

}  // namespace leisure
