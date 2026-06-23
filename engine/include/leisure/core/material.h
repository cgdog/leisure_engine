#pragma once

#include <string>
#include <unordered_map>

#include <glm/glm.hpp>

#include "leisure/core/resource.h"
#include "leisure/render/material.h"

namespace leisure {

/**
 * @brief Generic material resource with shader-addressable parameters.
 */
class Material : public Resource {
public:
    const std::string& GetName() const { return name_; }
    const MaterialParameters& GetParameters() const { return parameters_; }
    MaterialParameters& GetParameters() { return parameters_; }
    const std::unordered_map<std::string, std::string>& GetTexturePaths() const { return texture_paths_; }
    const std::string& GetTexturePath(const std::string& name) const {
        static const std::string empty;
        auto it = texture_paths_.find(name);
        return it == texture_paths_.end() ? empty : it->second;
    }

    void SetFloat(const std::string& name, float value) { parameters_.SetFloat(name, value); }
    void SetInt(const std::string& name, int32_t value) { parameters_.SetInt(name, value); }
    void SetVector2(const std::string& name, const glm::vec2& value) { parameters_.SetVector2(name, value); }
    void SetVector3(const std::string& name, const glm::vec3& value) { parameters_.SetVector3(name, value); }
    void SetVector4(const std::string& name, const glm::vec4& value) { parameters_.SetVector4(name, value); }
    void SetVector(const std::string& name, const glm::vec4& value) { parameters_.SetVector(name, value); }
    void SetMatrix4(const std::string& name, const glm::mat4& value) { parameters_.SetMatrix4(name, value); }
    void SetTexture(const std::string& name, TextureHandle texture) { parameters_.SetTexture(name, texture); }
    void SetTexturePath(const std::string& name, const std::string& path) { texture_paths_[name] = path; }

    friend class ResourceManager;

private:
    std::string name_;
    MaterialParameters parameters_;
    std::unordered_map<std::string, std::string> texture_paths_;
};

} // namespace leisure
