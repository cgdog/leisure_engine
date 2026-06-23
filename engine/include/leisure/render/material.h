#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "leisure/render/handles.h"
#include "leisure/render/shader.h"

namespace leisure {

struct MaterialValue {
    ShaderPropertyType type = ShaderPropertyType::Unknown;
    std::vector<uint8_t> data;
};

class MaterialParameters {
public:
    void SetFloat(const std::string& name, float value) {
        SetValue(name, ShaderPropertyType::Float, &value, sizeof(value));
    }

    void SetInt(const std::string& name, int32_t value) {
        SetValue(name, ShaderPropertyType::Int, &value, sizeof(value));
    }

    void SetVector2(const std::string& name, const glm::vec2& value) {
        SetValue(name, ShaderPropertyType::Vector2, &value, sizeof(value));
    }

    void SetVector3(const std::string& name, const glm::vec3& value) {
        SetValue(name, ShaderPropertyType::Vector3, &value, sizeof(value));
    }

    void SetVector4(const std::string& name, const glm::vec4& value) {
        SetValue(name, ShaderPropertyType::Vector4, &value, sizeof(value));
    }

    void SetVector(const std::string& name, const glm::vec4& value) {
        SetVector4(name, value);
    }

    void SetMatrix4(const std::string& name, const glm::mat4& value) {
        SetValue(name, ShaderPropertyType::Matrix4, &value, sizeof(value));
    }

    void SetTexture(const std::string& name, TextureHandle texture) {
        textures_[name] = texture;
    }

    const MaterialValue* GetValue(const std::string& name) const {
        auto it = values_.find(name);
        return it == values_.end() ? nullptr : &it->second;
    }

    TextureHandle GetTexture(const std::string& name) const {
        auto it = textures_.find(name);
        return it == textures_.end() ? INVALID_TEXTURE : it->second;
    }

    const std::unordered_map<std::string, MaterialValue>& GetValues() const { return values_; }
    const std::unordered_map<std::string, TextureHandle>& GetTextures() const { return textures_; }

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
};

} // namespace leisure
