#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <utility>

namespace leisure {

using Vec2 = glm::vec2;
using Vec3 = glm::vec3;
using Vec4 = glm::vec4;

using IVec2 = glm::ivec2;
using IVec3 = glm::ivec3;
using IVec4 = glm::ivec4;

using UVec2 = glm::uvec2;
using UVec3 = glm::uvec3;
using UVec4 = glm::uvec4;

using Mat2 = glm::mat2;
using Mat3 = glm::mat3;
using Mat4 = glm::mat4;

using Quat = glm::quat;

template <typename T>
auto Radians(T degrees) -> decltype(glm::radians(degrees)) {
    return glm::radians(degrees);
}

template <typename T>
constexpr T Pi() {
    return glm::pi<T>();
}

template <typename T>
constexpr T HalfPi() {
    return glm::half_pi<T>();
}

template <typename T>
auto Normalize(const T& value) -> decltype(glm::normalize(value)) {
    return glm::normalize(value);
}

template <typename T>
auto Length(const T& value) -> decltype(glm::length(value)) {
    return glm::length(value);
}

template <typename T>
auto Dot(const T& lhs, const T& rhs) -> decltype(glm::dot(lhs, rhs)) {
    return glm::dot(lhs, rhs);
}

inline Vec3 Cross(const Vec3& lhs, const Vec3& rhs) {
    return glm::cross(lhs, rhs);
}

template <typename T>
auto Clamp(const T& value, const T& min_value, const T& max_value)
    -> decltype(glm::clamp(value, min_value, max_value)) {
    return glm::clamp(value, min_value, max_value);
}

template <typename T>
auto Min(const T& lhs, const T& rhs) -> decltype(glm::min(lhs, rhs)) {
    return glm::min(lhs, rhs);
}

template <typename T>
auto Max(const T& lhs, const T& rhs) -> decltype(glm::max(lhs, rhs)) {
    return glm::max(lhs, rhs);
}

template <typename T, typename U>
auto Mix(const T& lhs, const T& rhs, const U& alpha)
    -> decltype(glm::mix(lhs, rhs, alpha)) {
    return glm::mix(lhs, rhs, alpha);
}

inline Mat4 LookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
    return glm::lookAt(eye, center, up);
}

inline Mat4 LookAtRH(const Vec3& eye, const Vec3& center, const Vec3& up) {
    return glm::lookAtRH(eye, center, up);
}

inline Mat4 Perspective(
    float fovy, float aspect, float z_near, float z_far) {
    return glm::perspective(fovy, aspect, z_near, z_far);
}

inline Mat4 PerspectiveRH_ZO(
    float fovy, float aspect, float z_near, float z_far) {
    return glm::perspectiveRH_ZO(fovy, aspect, z_near, z_far);
}

template <typename... Args>
auto Ortho(Args&&... args)
    -> decltype(glm::ortho(std::forward<Args>(args)...)) {
    return glm::ortho(std::forward<Args>(args)...);
}

template <typename... Args>
auto OrthoRH_ZO(Args&&... args)
    -> decltype(glm::orthoRH_ZO(std::forward<Args>(args)...)) {
    return glm::orthoRH_ZO(std::forward<Args>(args)...);
}

inline Mat4 Translate(const Mat4& matrix, const Vec3& offset) {
    return glm::translate(matrix, offset);
}

inline Mat4 Scale(const Mat4& matrix, const Vec3& scale) {
    return glm::scale(matrix, scale);
}

inline Mat4 Rotate(const Mat4& matrix, float angle, const Vec3& axis) {
    return glm::rotate(matrix, angle, axis);
}

template <typename T>
auto Inverse(const T& value) -> decltype(glm::inverse(value)) {
    return glm::inverse(value);
}

inline Quat AngleAxis(float angle, const Vec3& axis) {
    return glm::angleAxis(angle, axis);
}

inline Quat QuatLookAtRH(const Vec3& direction, const Vec3& up) {
    return glm::quatLookAtRH(direction, up);
}

inline Quat Slerp(const Quat& lhs, const Quat& rhs, float alpha) {
    return glm::slerp(lhs, rhs, alpha);
}

inline Mat4 Mat4Cast(const Quat& quaternion) {
    return glm::mat4_cast(quaternion);
}

inline Quat QuatCast(const Mat3& matrix) {
    return glm::quat_cast(matrix);
}

inline Vec3 EulerAngles(const Quat& quaternion) {
    return glm::eulerAngles(quaternion);
}

template <typename T>
auto ValuePtr(T& value) -> decltype(glm::value_ptr(value)) {
    return glm::value_ptr(value);
}

template <typename T>
auto ValuePtr(const T& value) -> decltype(glm::value_ptr(value)) {
    return glm::value_ptr(value);
}

}  // namespace leisure
