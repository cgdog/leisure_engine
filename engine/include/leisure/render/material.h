#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/render/handles.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_state.h"
#include "leisure/render/shader.h"

namespace leisure {

/** Typed raw shader-property value stored by a shader parameter block. */
struct MaterialValue {
  /** Reflected shader property type. */
  ShaderPropertyType type = ShaderPropertyType::Unknown;
  /** Byte representation copied into push constants or uniforms. */
  std::vector<uint8_t> data;
};

/** Buffer handle plus optional byte range bound to a shader parameter. */
struct MaterialBufferBinding {
  BufferHandle buffer = INVALID_BUFFER;
  size_t offset = 0;
  size_t range = 0;
};

/** Name-keyed shader values, textures, and buffers shared by binding domains.
 */
class ShaderParameterBlock {
public:
  /** Sets a scalar floating-point property. */
  void SetFloat(const std::string &name, float value) {
    SetValue(name, ShaderPropertyType::Float, &value, sizeof(value));
  }
  void SetFloat(ParameterId id, float value) {
    SetValue(id, ShaderPropertyType::Float, &value, sizeof(value));
  }

  /** Sets a scalar signed-integer property. */
  void SetInt(const std::string &name, int32_t value) {
    SetValue(name, ShaderPropertyType::Int, &value, sizeof(value));
  }
  void SetInt(ParameterId id, int32_t value) {
    SetValue(id, ShaderPropertyType::Int, &value, sizeof(value));
  }

  /** Sets a two-component vector property. */
  void SetVector2(const std::string &name, const Vec2 &value) {
    SetValue(name, ShaderPropertyType::Vector2, &value, sizeof(value));
  }
  void SetVector2(ParameterId id, const Vec2 &value) {
    SetValue(id, ShaderPropertyType::Vector2, &value, sizeof(value));
  }

  /** Sets a three-component vector property. */
  void SetVector3(const std::string &name, const Vec3 &value) {
    SetValue(name, ShaderPropertyType::Vector3, &value, sizeof(value));
  }
  void SetVector3(ParameterId id, const Vec3 &value) {
    SetValue(id, ShaderPropertyType::Vector3, &value, sizeof(value));
  }

  /** Sets a four-component vector property. */
  void SetVector4(const std::string &name, const Vec4 &value) {
    SetValue(name, ShaderPropertyType::Vector4, &value, sizeof(value));
  }
  void SetVector4(ParameterId id, const Vec4 &value) {
    SetValue(id, ShaderPropertyType::Vector4, &value, sizeof(value));
  }

  void SetVector(const std::string &name, const Vec4 &value) {
    SetVector4(name, value);
  }

  /** Sets a four-by-four matrix property. */
  void SetMatrix4(const std::string &name, const Mat4 &value) {
    SetValue(name, ShaderPropertyType::Matrix4, &value, sizeof(value));
  }
  void SetMatrix4(ParameterId id, const Mat4 &value) {
    SetValue(id, ShaderPropertyType::Matrix4, &value, sizeof(value));
  }

  /** Binds a renderer texture to a named descriptor. */
  void SetTexture(const std::string &name, TextureHandle texture) {
    textures_[name] = texture;
    texture_ids_[ParameterId::FromName(name)] = texture;
  }
  void SetTexture(ParameterId id, TextureHandle texture) {
    RememberName(id);
    texture_ids_[id] = texture;
  }

  /** Binds a renderer buffer and optional byte range. */
  void SetBuffer(const std::string &name, BufferHandle buffer,
                 size_t offset = 0, size_t range = 0) {
    buffers_[name] = {buffer, offset, range};
    buffer_ids_[ParameterId::FromName(name)] = {buffer, offset, range};
  }
  void SetBuffer(ParameterId id, BufferHandle buffer, size_t offset = 0,
                 size_t range = 0) {
    RememberName(id);
    buffer_ids_[id] = {buffer, offset, range};
  }

  /** Returns a stored scalar/vector/matrix value, or nullptr. */
  const MaterialValue *GetValue(const std::string &name) const {
    return GetValue(ParameterId::FromName(name));
  }
  const MaterialValue *GetValue(ParameterId id) const {
    auto it = value_ids_.find(id);
    return it == value_ids_.end() ? nullptr : &it->second;
  }

  /** Copies an already typed value, used by schema migration. */
  void SetValue(const std::string &name, const MaterialValue &value) {
    values_[name] = value;
    value_ids_[ParameterId::FromName(name)] = value;
  }
  void SetValue(ParameterId id, const MaterialValue &value) {
    RememberName(id);
    value_ids_[id] = value;
  }

  /** Returns a named texture, or INVALID_TEXTURE. */
  TextureHandle GetTexture(const std::string &name) const {
    return GetTexture(ParameterId::FromName(name));
  }
  TextureHandle GetTexture(ParameterId id) const {
    auto it = texture_ids_.find(id);
    return it == texture_ids_.end() ? INVALID_TEXTURE : it->second;
  }
  const MaterialBufferBinding *GetBuffer(ParameterId id) const {
    auto it = buffer_ids_.find(id);
    return it == buffer_ids_.end() ? nullptr : &it->second;
  }

  const std::unordered_map<std::string, MaterialValue> &GetValues() const {
    return values_;
  }
  const std::unordered_map<std::string, TextureHandle> &GetTextures() const {
    return textures_;
  }
  const std::unordered_map<std::string, MaterialBufferBinding> &
  GetBuffers() const {
    return buffers_;
  }
  const std::unordered_map<ParameterId, MaterialValue, ParameterIdHash> &
  GetValuesById() const {
    return value_ids_;
  }
  const std::unordered_map<ParameterId, TextureHandle, ParameterIdHash> &
  GetTexturesById() const {
    return texture_ids_;
  }
  const std::unordered_map<ParameterId, MaterialBufferBinding,
                           ParameterIdHash> &
  GetBuffersById() const {
    return buffer_ids_;
  }
  /** Returns a source name retained for tooling/diagnostics, when available. */
  std::string GetDiagnosticName(ParameterId id) const {
    if (const auto found = id_names_.find(id); found != id_names_.end()) {
      return found->second;
    }
    for (const auto &[name, value] : values_) {
      (void)value;
      if (ParameterId::FromName(name) == id)
        return name;
    }
    for (const auto &[name, texture] : textures_) {
      (void)texture;
      if (ParameterId::FromName(name) == id)
        return name;
    }
    for (const auto &[name, buffer] : buffers_) {
      (void)buffer;
      if (ParameterId::FromName(name) == id)
        return name;
    }
    return {};
  }

  /** Overlays every parameter from other onto this collection. */
  void MergeFrom(const ShaderParameterBlock &other) {
    for (const auto &[name, value] : other.values_)
      values_[name] = value;
    for (const auto &[name, texture] : other.textures_)
      textures_[name] = texture;
    for (const auto &[name, buffer] : other.buffers_)
      buffers_[name] = buffer;
    for (const auto &[id, value] : other.value_ids_)
      value_ids_[id] = value;
    for (const auto &[id, texture] : other.texture_ids_)
      texture_ids_[id] = texture;
    for (const auto &[id, buffer] : other.buffer_ids_)
      buffer_ids_[id] = buffer;
    for (const auto &[id, name] : other.id_names_)
      id_names_[id] = name;
  }

private:
  void SetValue(const std::string &name, ShaderPropertyType type,
                const void *data, size_t size) {
    MaterialValue value;
    value.type = type;
    value.data.resize(size);
    std::memcpy(value.data.data(), data, size);
    values_[name] = std::move(value);
    value_ids_[ParameterId::FromName(name)] = values_[name];
  }
  void SetValue(ParameterId id, ShaderPropertyType type, const void *data,
                size_t size) {
    RememberName(id);
    MaterialValue value;
    value.type = type;
    value.data.resize(size);
    std::memcpy(value.data.data(), data, size);
    value_ids_[id] = std::move(value);
  }

  std::unordered_map<std::string, MaterialValue> values_;
  std::unordered_map<std::string, TextureHandle> textures_;
  std::unordered_map<std::string, MaterialBufferBinding> buffers_;
  std::unordered_map<ParameterId, MaterialValue, ParameterIdHash> value_ids_;
  std::unordered_map<ParameterId, TextureHandle, ParameterIdHash> texture_ids_;
  std::unordered_map<ParameterId, MaterialBufferBinding, ParameterIdHash>
      buffer_ids_;
  std::unordered_map<ParameterId, std::string, ParameterIdHash> id_names_;

  void RememberName(ParameterId id) {
    if (!id.debug_name.empty()) {
      id_names_[id] = std::string(id.debug_name);
    }
  }
};

/** Persistent parameters belonging to a scene material instance. */
class MaterialParameters final : public ShaderParameterBlock {};

/** Ephemeral parameters belonging to one technical render/compute pass. */
class PassParameters final : public ShaderParameterBlock {
public:
  using ShaderParameterBlock::SetBuffer;
  using ShaderParameterBlock::SetTexture;
  /** Binds a graph-declared texture view for one technical pass. */
  void SetTexture(const std::string &name, RenderGraphTextureView texture) {
    graph_textures_[name] = texture;
    graph_texture_ids_[ParameterId::FromName(name)] = texture;
  }
  void SetTexture(ParameterId id, RenderGraphTextureView texture) {
    graph_texture_ids_[id] = texture;
  }

  /** Binds a graph-declared buffer view for one technical pass. */
  void SetBuffer(const std::string &name, RenderGraphBufferView buffer) {
    graph_buffers_[name] = buffer;
    graph_buffer_ids_[ParameterId::FromName(name)] = buffer;
  }
  void SetBuffer(ParameterId id, RenderGraphBufferView buffer) {
    graph_buffer_ids_[id] = buffer;
  }

  const std::unordered_map<std::string, RenderGraphTextureView> &
  GetGraphTextures() const {
    return graph_textures_;
  }

  const std::unordered_map<std::string, RenderGraphBufferView> &
  GetGraphBuffers() const {
    return graph_buffers_;
  }
  const std::unordered_map<ParameterId, RenderGraphTextureView,
                           ParameterIdHash> &
  GetGraphTexturesById() const {
    return graph_texture_ids_;
  }
  const std::unordered_map<ParameterId, RenderGraphBufferView,
                           ParameterIdHash> &
  GetGraphBuffersById() const {
    return graph_buffer_ids_;
  }

  void MergeFrom(const PassParameters &other) {
    ShaderParameterBlock::MergeFrom(other);
    for (const auto &[name, texture] : other.graph_textures_) {
      graph_textures_[name] = texture;
    }
    for (const auto &[name, buffer] : other.graph_buffers_) {
      graph_buffers_[name] = buffer;
    }
    for (const auto &[id, texture] : other.graph_texture_ids_) {
      graph_texture_ids_[id] = texture;
    }
    for (const auto &[id, buffer] : other.graph_buffer_ids_) {
      graph_buffer_ids_[id] = buffer;
    }
  }

private:
  std::unordered_map<std::string, RenderGraphTextureView> graph_textures_;
  std::unordered_map<std::string, RenderGraphBufferView> graph_buffers_;
  std::unordered_map<ParameterId, RenderGraphTextureView, ParameterIdHash>
      graph_texture_ids_;
  std::unordered_map<ParameterId, RenderGraphBufferView, ParameterIdHash>
      graph_buffer_ids_;
};

} // namespace leisure
