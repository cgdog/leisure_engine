#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/render/handles.h"
#include "leisure/render/render_state.h"
#include "leisure/render/shader.h"

namespace leisure {

/** Typed raw shader-property value stored by MaterialParameters. */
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

/** Name-keyed shader values, textures, and buffers for one material draw. */
class MaterialParameters {
public:
    /** Sets a scalar floating-point property. */
    void SetFloat(const std::string& name, float value) {
        SetValue(name, ShaderPropertyType::Float, &value, sizeof(value));
    }

    /** Sets a scalar signed-integer property. */
    void SetInt(const std::string& name, int32_t value) {
        SetValue(name, ShaderPropertyType::Int, &value, sizeof(value));
    }

    /** Sets a two-component vector property. */
    void SetVector2(const std::string& name, const Vec2& value) {
        SetValue(name, ShaderPropertyType::Vector2, &value, sizeof(value));
    }

    /** Sets a three-component vector property. */
    void SetVector3(const std::string& name, const Vec3& value) {
        SetValue(name, ShaderPropertyType::Vector3, &value, sizeof(value));
    }

    /** Sets a four-component vector property. */
    void SetVector4(const std::string& name, const Vec4& value) {
        SetValue(name, ShaderPropertyType::Vector4, &value, sizeof(value));
    }

    void SetVector(const std::string& name, const Vec4& value) {
        SetVector4(name, value);
    }

    /** Sets a four-by-four matrix property. */
    void SetMatrix4(const std::string& name, const Mat4& value) {
        SetValue(name, ShaderPropertyType::Matrix4, &value, sizeof(value));
    }

    /** Binds a renderer texture to a named descriptor. */
    void SetTexture(const std::string& name, TextureHandle texture) {
        textures_[name] = texture;
    }

    /** Binds a renderer buffer and optional byte range. */
    void SetBuffer(const std::string& name, BufferHandle buffer,
                   size_t offset = 0, size_t range = 0) {
        buffers_[name] = {buffer, offset, range};
    }

    /** Returns a stored scalar/vector/matrix value, or nullptr. */
    const MaterialValue* GetValue(const std::string& name) const {
        auto it = values_.find(name);
        return it == values_.end() ? nullptr : &it->second;
    }

    /** Copies an already typed value, used by schema migration. */
    void SetValue(const std::string& name, const MaterialValue& value) {
        values_[name] = value;
    }

    /** Returns a named texture, or INVALID_TEXTURE. */
    TextureHandle GetTexture(const std::string& name) const {
        auto it = textures_.find(name);
        return it == textures_.end() ? INVALID_TEXTURE : it->second;
    }

    const std::unordered_map<std::string, MaterialValue>& GetValues() const { return values_; }
    const std::unordered_map<std::string, TextureHandle>& GetTextures() const { return textures_; }
    const std::unordered_map<std::string, MaterialBufferBinding>& GetBuffers() const {
        return buffers_;
    }

    /** Overlays every parameter from other onto this collection. */
    void MergeFrom(const MaterialParameters& other) {
        for (const auto& [name, value] : other.values_) values_[name] = value;
        for (const auto& [name, texture] : other.textures_) textures_[name] = texture;
        for (const auto& [name, buffer] : other.buffers_) buffers_[name] = buffer;
    }

private:
    void SetValue(const std::string& name, ShaderPropertyType type, const void* data, size_t size) {
        MaterialValue value;
        value.type = type;
        value.data.resize(size);
        std::memcpy(value.data.data(), data, size);
        values_[name] = std::move(value);
    }

    std::unordered_map<std::string, MaterialValue> values_;
    std::unordered_map<std::string, TextureHandle> textures_;
    std::unordered_map<std::string, MaterialBufferBinding> buffers_;
};

} // namespace leisure
