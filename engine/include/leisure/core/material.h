#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

#include <leisure/math/math.h>

#include "leisure/core/resource.h"
#include "leisure/render/material.h"

namespace leisure {

/**
 * @brief Material-facing shader/pass resource referenced by materials.
 *
 * Renderer backends may still create concrete RHI pipeline variants for
 * render-target formats and other fixed state behind this handle.
 */
class MaterialPipeline : public Resource {
public:
    MaterialPipeline() = default;
    explicit MaterialPipeline(
        PipelineHandle handle, std::string name = {})
        : name_(std::move(name)), handle_(handle) {}

    const std::string& GetName() const { return name_; }
    PipelineHandle GetHandle() const { return handle_; }
    bool IsValid() const { return handle_ != INVALID_PIPELINE; }

private:
    friend class RenderAssetManager;

    void SetName(std::string name) { name_ = std::move(name); }
    void SetHandle(PipelineHandle handle) { handle_ = handle; }

    std::string name_;
    PipelineHandle handle_ = INVALID_PIPELINE;
};

// Backward-compatible name kept while examples and downstream code migrate to
// the material-facing Shader terminology.
using Shader = MaterialPipeline;

/**
 * @brief Generic material resource with shader-addressable parameters.
 */
class Material : public Resource {
public:
    const std::string& GetName() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }
    void SetShader(std::shared_ptr<Shader> shader) {
        shader_ = std::move(shader);
    }
    std::shared_ptr<Shader> GetShader() const {
        return shader_;
    }
    void SetPipeline(std::shared_ptr<MaterialPipeline> pipeline) {
        SetShader(std::move(pipeline));
    }
    std::shared_ptr<MaterialPipeline> GetPipeline() const {
        return shader_;
    }
    PipelineHandle GetPipelineHandle() const {
        return shader_ ? shader_->GetHandle() : INVALID_PIPELINE;
    }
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
    void SetVector2(const std::string& name, const Vec2& value) { parameters_.SetVector2(name, value); }
    void SetVector3(const std::string& name, const Vec3& value) { parameters_.SetVector3(name, value); }
    void SetVector4(const std::string& name, const Vec4& value) { parameters_.SetVector4(name, value); }
    void SetVector(const std::string& name, const Vec4& value) { parameters_.SetVector(name, value); }
    void SetMatrix4(const std::string& name, const Mat4& value) { parameters_.SetMatrix4(name, value); }
    void SetTexture(const std::string& name, TextureHandle texture) { parameters_.SetTexture(name, texture); }
    void SetTexturePath(const std::string& name, const std::string& path) { texture_paths_[name] = path; }

    friend class ResourceManager;

private:
    std::string name_;
    std::shared_ptr<Shader> shader_;
    MaterialParameters parameters_;
    std::unordered_map<std::string, std::string> texture_paths_;
};

struct PBRMaterialDesc {
    Vec4 base_color_factor = Vec4(1.0f);
    float metallic_factor = 0.0f;
    float roughness_factor = 0.5f;
    float occlusion_strength = 1.0f;
    float emissive_strength = 0.0f;
    bool use_albedo_texture = false;
    bool use_normal_texture = false;
    bool use_metallic_roughness_texture = false;
    bool use_occlusion_texture = false;
    bool use_emissive_texture = false;
    bool use_ibl = false;
};

struct PBRRefractionMaterialDesc {
    PBRMaterialDesc base;
    Vec3 refraction_tint = Vec3(0.78f, 0.92f, 1.0f);
    float refraction_strength = 0.0f;
    float index_of_refraction = 1.45f;
    float thickness = 0.35f;
    float attenuation_distance = 1.5f;
    float refraction_lod_bias = 0.0f;
};

struct PBRScatteringMaterialDesc {
    PBRMaterialDesc base;
    Vec3 scattering_color = Vec3(1.0f, 0.42f, 0.24f);
    float scattering_strength = 0.0f;
    float scattering_power = 3.0f;
    float scattering_distortion = 0.35f;
    float scattering_wrap = 0.45f;
    float scattering_thickness = 0.65f;
};

inline Material CreatePBRMaterial(const PBRMaterialDesc& desc) {
    Material material;
    material.SetVector4("baseColorFactor", desc.base_color_factor);
    material.SetFloat("metallicFactor", desc.metallic_factor);
    material.SetFloat("roughnessFactor", desc.roughness_factor);
    material.SetFloat("occlusionStrength", desc.occlusion_strength);
    material.SetFloat("emissiveStrength", desc.emissive_strength);
    material.SetInt("useAlbedoTexture", desc.use_albedo_texture ? 1 : 0);
    material.SetInt("useNormalTexture", desc.use_normal_texture ? 1 : 0);
    material.SetInt(
        "useMetallicRoughnessTexture",
        desc.use_metallic_roughness_texture ? 1 : 0);
    material.SetInt("useOcclusionTexture", desc.use_occlusion_texture ? 1 : 0);
    material.SetInt("useEmissiveTexture", desc.use_emissive_texture ? 1 : 0);
    material.SetInt("useIBL", desc.use_ibl ? 1 : 0);
    return material;
}

inline Material CreatePBRMaterial(
    const Vec4& base_color_factor,
    float roughness_factor = 0.5f,
    float metallic_factor = 0.0f) {
    PBRMaterialDesc desc;
    desc.base_color_factor = base_color_factor;
    desc.roughness_factor = roughness_factor;
    desc.metallic_factor = metallic_factor;
    return CreatePBRMaterial(desc);
}

inline Material CreatePBRRefractionMaterial(
    const PBRRefractionMaterialDesc& desc) {
    Material material = CreatePBRMaterial(desc.base);
    material.SetVector4(
        "refractionTintStrength",
        Vec4(desc.refraction_tint, desc.refraction_strength));
    material.SetVector4(
        "refractionParams",
        Vec4(desc.index_of_refraction, desc.thickness,
             desc.attenuation_distance, desc.refraction_lod_bias));
    return material;
}

inline Material CreatePBRScatteringMaterial(
    const PBRScatteringMaterialDesc& desc) {
    Material material = CreatePBRMaterial(desc.base);
    material.SetVector4(
        "scatteringColorStrength",
        Vec4(desc.scattering_color, desc.scattering_strength));
    material.SetVector4(
        "scatteringParams",
        Vec4(desc.scattering_power, desc.scattering_distortion,
             desc.scattering_wrap, desc.scattering_thickness));
    return material;
}

} // namespace leisure
