#pragma once

#include <span>
#include <string_view>

#include <leisure/math/math.h>

namespace leisure {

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
    virtual ~ToolUI() = default;

    virtual void SetNextWindowSize(
        float width, float height,
        ToolUICondition condition = ToolUICondition::FirstUse) = 0;
    virtual void SetNextWindowPosition(
        float x, float y,
        ToolUICondition condition = ToolUICondition::FirstUse) = 0;
    virtual float GetDisplayWidth() const = 0;
    virtual float GetDisplayHeight() const = 0;
    virtual bool BeginWindow(std::string_view title) = 0;
    virtual void EndWindow() = 0;

    virtual void Text(std::string_view text) = 0;
    virtual void TextFormat(const char* format, ...) = 0;
    virtual void Separator() = 0;
    virtual bool Checkbox(std::string_view label, bool* value) = 0;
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

    virtual bool WantsKeyboardCapture() const = 0;
    virtual bool WantsMouseCapture() const = 0;
};

}  // namespace leisure
