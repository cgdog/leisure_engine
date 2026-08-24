#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/core/resource.h"
#include "leisure/render/material.h"

namespace leisure {

/** glTF-compatible surface alpha contract retained by imported materials. */
enum class MaterialAlphaMode : int32_t {
  Opaque = 0,
  Mask = 1,
  Blend = 2,
};

/** Packs alpha mode and a normalized 16-bit cutoff into one shader word. */
inline int32_t PackMaterialAlphaState(MaterialAlphaMode mode, float cutoff) {
  const auto cutoff_u16 = static_cast<uint32_t>(
      std::clamp(cutoff, 0.0f, 1.0f) * 65535.0f + 0.5f);
  return static_cast<int32_t>(
      (cutoff_u16 << 8u) | (static_cast<uint32_t>(mode) & 0x3u));
}

inline MaterialAlphaMode UnpackMaterialAlphaMode(int32_t packed) {
  return static_cast<MaterialAlphaMode>(static_cast<uint32_t>(packed) & 0x3u);
}

inline float UnpackMaterialAlphaCutoff(int32_t packed) {
  return static_cast<float>((static_cast<uint32_t>(packed) >> 8u) & 0xffffu) /
         65535.0f;
}

/**
 * @brief Generic material resource with shader-addressable parameters.
 */
class Material : public Resource {
public:
  /** Returns or sets the diagnostic material name. */
  const std::string &GetName() const { return name_; }
  void SetName(const std::string &name) { name_ = name; }
  /** Sets or returns the high-level Shader used by this material. */
  void SetShader(ShaderHandle shader) {
    shader_ = shader;
    shader_version_ = 0;
  }
  ShaderHandle GetShader() const { return shader_; }
  void SetShaderVersion(uint64_t version) { shader_version_ = version; }
  uint64_t GetShaderVersion() const { return shader_version_; }
  /** Fixed-function GPU state selected independently of Shader code. */
  const RenderState &GetRenderState() const { return render_state_; }
  RenderState &GetRenderState() { return render_state_; }
  void SetRenderState(const RenderState &state) { render_state_ = state; }
  /**
   * Orders blended surfaces independently of camera distance.
   *
   * Lower priorities are composed first. Draws with the same priority retain
   * the renderer's stable back-to-front distance ordering.
   */
  void SetTransparentPriority(int32_t priority) {
    transparent_priority_ = priority;
  }
  int32_t GetTransparentPriority() const { return transparent_priority_; }
  /** Selects opaque, cutout, or blended surface coverage. */
  void SetAlphaMode(MaterialAlphaMode mode) { alpha_mode_ = mode; }
  MaterialAlphaMode GetAlphaMode() const { return alpha_mode_; }
  /** Alpha threshold used when GetAlphaMode() is Mask. */
  void SetAlphaCutoff(float cutoff) {
    alpha_cutoff_ = std::clamp(cutoff, 0.0f, 1.0f);
  }
  float GetAlphaCutoff() const { return alpha_cutoff_; }
  /** Controls two-sided rasterization while retaining the material contract. */
  void SetDoubleSided(bool double_sided) {
    double_sided_ = double_sided;
    render_state_.cull_mode = double_sided ? CullMode::None : CullMode::Back;
  }
  bool IsDoubleSided() const { return double_sided_; }
  /** Enables or disables a declared Shader compile keyword. */
  void EnableKeyword(const std::string &keyword) {
    if (keyword.empty() || IsKeywordEnabled(keyword)) {
      return;
    }
    keywords_.push_back(keyword);
    std::sort(keywords_.begin(), keywords_.end());
  }
  void DisableKeyword(const std::string &keyword) {
    keywords_.erase(std::remove(keywords_.begin(), keywords_.end(), keyword),
                    keywords_.end());
  }
  bool IsKeywordEnabled(const std::string &keyword) const {
    return std::binary_search(keywords_.begin(), keywords_.end(), keyword);
  }
  const std::vector<std::string> &GetEnabledKeywords() const {
    return keywords_;
  }
  /** Returns shader-addressable material parameters. */
  const MaterialParameters &GetParameters() const { return parameters_; }
  MaterialParameters &GetParameters() { return parameters_; }
  /** Returns serialized source paths associated with texture parameters. */
  const std::unordered_map<std::string, std::string> &GetTexturePaths() const {
    return texture_paths_;
  }
  const std::string &GetTexturePath(const std::string &name) const {
    static const std::string empty;
    auto it = texture_paths_.find(name);
    return it == texture_paths_.end() ? empty : it->second;
  }

  /** Convenience setters forwarded to MaterialParameters. */
  void SetFloatDynamic(const std::string &name, float value) {
    parameters_.SetFloat(name, value);
  }
  void SetFloat(ParameterId id, float value) {
    parameters_.SetFloat(id, value);
  }
  void SetIntDynamic(const std::string &name, int32_t value) {
    parameters_.SetInt(name, value);
  }
  void SetInt(ParameterId id, int32_t value) { parameters_.SetInt(id, value); }
  void SetVector2Dynamic(const std::string &name, const Vec2 &value) {
    parameters_.SetVector2(name, value);
  }
  void SetVector2(ParameterId id, const Vec2 &value) {
    parameters_.SetVector2(id, value);
  }
  void SetVector3Dynamic(const std::string &name, const Vec3 &value) {
    parameters_.SetVector3(name, value);
  }
  void SetVector3(ParameterId id, const Vec3 &value) {
    parameters_.SetVector3(id, value);
  }
  void SetVector4Dynamic(const std::string &name, const Vec4 &value) {
    parameters_.SetVector4(name, value);
  }
  void SetVector4(ParameterId id, const Vec4 &value) {
    parameters_.SetVector4(id, value);
  }
  void SetVector(ParameterId id, const Vec4 &value) {
    parameters_.SetVector4(id, value);
  }
  void SetVectorDynamic(const std::string &name, const Vec4 &value) {
    parameters_.SetVector(name, value);
  }
  void SetMatrix4Dynamic(const std::string &name, const Mat4 &value) {
    parameters_.SetMatrix4(name, value);
  }
  void SetMatrix4(ParameterId id, const Mat4 &value) {
    parameters_.SetMatrix4(id, value);
  }
  void SetTextureDynamic(const std::string &name, TextureHandle texture) {
    parameters_.SetTexture(name, texture);
  }
  void SetTexture(ParameterId id, TextureHandle texture) {
    parameters_.SetTexture(id, texture);
  }
  void SetTexturePath(const std::string &name, const std::string &path) {
    texture_paths_[name] = path;
  }

  friend class ResourceManager;

private:
  std::string name_;
  ShaderHandle shader_ = INVALID_SHADER;
  uint64_t shader_version_ = 0;
  RenderState render_state_;
  int32_t transparent_priority_ = 0;
  MaterialAlphaMode alpha_mode_ = MaterialAlphaMode::Opaque;
  float alpha_cutoff_ = 0.5f;
  bool double_sided_ = false;
  MaterialParameters parameters_;
  std::vector<std::string> keywords_;
  std::unordered_map<std::string, std::string> texture_paths_;
};

/**
 * Sparse overrides layered over a renderer-owned parent Material resource.
 * Shader identity and defaults are inherited from the parent chain.
 */
class MaterialInstance {
public:
  explicit MaterialInstance(MaterialHandle parent = INVALID_MATERIAL)
      : parent_(parent) {}

  MaterialHandle GetParent() const { return parent_; }
  void SetParent(MaterialHandle parent) { parent_ = parent; }
  MaterialParameters &GetOverrides() { return overrides_; }
  const MaterialParameters &GetOverrides() const { return overrides_; }
  void SetRenderState(const RenderState &state) {
    render_state_override_ = state;
  }
  void ClearRenderStateOverride() { render_state_override_.reset(); }
  const std::optional<RenderState> &GetRenderStateOverride() const {
    return render_state_override_;
  }
  void SetTransparentPriority(int32_t priority) {
    transparent_priority_override_ = priority;
  }
  void ClearTransparentPriorityOverride() {
    transparent_priority_override_.reset();
  }
  const std::optional<int32_t> &GetTransparentPriorityOverride() const {
    return transparent_priority_override_;
  }

  void SetFloatDynamic(const std::string &name, float value) {
    overrides_.SetFloat(name, value);
  }
  void SetFloat(ParameterId id, float value) { overrides_.SetFloat(id, value); }
  void SetIntDynamic(const std::string &name, int32_t value) {
    overrides_.SetInt(name, value);
  }
  void SetInt(ParameterId id, int32_t value) { overrides_.SetInt(id, value); }
  void SetVector2Dynamic(const std::string &name, const Vec2 &value) {
    overrides_.SetVector2(name, value);
  }
  void SetVector2(ParameterId id, const Vec2 &value) {
    overrides_.SetVector2(id, value);
  }
  void SetVector3Dynamic(const std::string &name, const Vec3 &value) {
    overrides_.SetVector3(name, value);
  }
  void SetVector3(ParameterId id, const Vec3 &value) {
    overrides_.SetVector3(id, value);
  }
  void SetVector4Dynamic(const std::string &name, const Vec4 &value) {
    overrides_.SetVector4(name, value);
  }
  void SetVector4(ParameterId id, const Vec4 &value) {
    overrides_.SetVector4(id, value);
  }
  void SetMatrix4Dynamic(const std::string &name, const Mat4 &value) {
    overrides_.SetMatrix4(name, value);
  }
  void SetMatrix4(ParameterId id, const Mat4 &value) {
    overrides_.SetMatrix4(id, value);
  }
  void SetTextureDynamic(const std::string &name, TextureHandle texture) {
    overrides_.SetTexture(name, texture);
  }
  void SetTexture(ParameterId id, TextureHandle texture) {
    overrides_.SetTexture(id, texture);
  }
  void SetBufferDynamic(const std::string &name, BufferHandle buffer,
                        size_t offset = 0, size_t range = 0) {
    overrides_.SetBuffer(name, buffer, offset, range);
  }
  void SetBuffer(ParameterId id, BufferHandle buffer, size_t offset = 0,
                 size_t range = 0) {
    overrides_.SetBuffer(id, buffer, offset, range);
  }

  void EnableKeyword(const std::string &keyword) {
    EraseKeyword(&disabled_keywords_, keyword);
    InsertKeyword(&enabled_keywords_, keyword);
  }
  void DisableKeyword(const std::string &keyword) {
    EraseKeyword(&enabled_keywords_, keyword);
    InsertKeyword(&disabled_keywords_, keyword);
  }
  void ClearKeywordOverride(const std::string &keyword) {
    EraseKeyword(&enabled_keywords_, keyword);
    EraseKeyword(&disabled_keywords_, keyword);
  }
  const std::vector<std::string> &GetEnabledKeywords() const {
    return enabled_keywords_;
  }
  const std::vector<std::string> &GetDisabledKeywords() const {
    return disabled_keywords_;
  }

private:
  static void InsertKeyword(std::vector<std::string> *keywords,
                            const std::string &keyword) {
    if (!keywords || keyword.empty())
      return;
    const auto position =
        std::lower_bound(keywords->begin(), keywords->end(), keyword);
    if (position == keywords->end() || *position != keyword) {
      keywords->insert(position, keyword);
    }
  }
  static void EraseKeyword(std::vector<std::string> *keywords,
                           const std::string &keyword) {
    if (!keywords)
      return;
    const auto position =
        std::lower_bound(keywords->begin(), keywords->end(), keyword);
    if (position != keywords->end() && *position == keyword) {
      keywords->erase(position);
    }
  }

  MaterialHandle parent_ = INVALID_MATERIAL;
  MaterialParameters overrides_;
  std::optional<RenderState> render_state_override_;
  std::optional<int32_t> transparent_priority_override_;
  std::vector<std::string> enabled_keywords_;
  std::vector<std::string> disabled_keywords_;
};

/** Scalar factors and texture feature flags for built-in PBR shaders. */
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

/** PBR base plus opaque scene-color refraction parameters. */
struct PBRRefractionMaterialDesc {
  PBRMaterialDesc base;
  Vec3 refraction_tint = Vec3(0.78f, 0.92f, 1.0f);
  float refraction_strength = 0.0f;
  float index_of_refraction = 1.45f;
  float thickness = 0.35f;
  float attenuation_distance = 1.5f;
  float refraction_lod_bias = 0.0f;
};

/** PBR base plus back-light scattering parameters. */
struct PBRScatteringMaterialDesc {
  PBRMaterialDesc base;
  Vec3 scattering_color = Vec3(1.0f, 0.42f, 0.24f);
  float scattering_strength = 0.0f;
  float scattering_power = 3.0f;
  float scattering_distortion = 0.35f;
  float scattering_wrap = 0.45f;
  float scattering_thickness = 0.65f;
};

/** Creates parameterized materials for built-in PBR shader variants. */
inline Material CreatePBRMaterial(const PBRMaterialDesc &desc) {
  Material material;
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                      desc.base_color_factor);
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"),
                    desc.metallic_factor);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"),
                    desc.roughness_factor);
  material.SetFloat(leisure::ParameterId::Literal("occlusionStrength"),
                    desc.occlusion_strength);
  material.SetFloat(leisure::ParameterId::Literal("emissiveStrength"),
                    desc.emissive_strength);
  material.SetInt(leisure::ParameterId::Literal("useAlbedoTexture"),
                  desc.use_albedo_texture ? 1 : 0);
  material.SetInt(leisure::ParameterId::Literal("useNormalTexture"),
                  desc.use_normal_texture ? 1 : 0);
  material.SetInt(leisure::ParameterId::Literal("useMetallicRoughnessTexture"),
                  desc.use_metallic_roughness_texture ? 1 : 0);
  material.SetInt(leisure::ParameterId::Literal("useOcclusionTexture"),
                  desc.use_occlusion_texture ? 1 : 0);
  material.SetInt(leisure::ParameterId::Literal("useEmissiveTexture"),
                  desc.use_emissive_texture ? 1 : 0);
  material.SetInt(leisure::ParameterId::Literal("useIBL"),
                  desc.use_ibl ? 1 : 0);
  return material;
}

inline Material CreatePBRMaterial(const Vec4 &base_color_factor,
                                  float roughness_factor = 0.5f,
                                  float metallic_factor = 0.0f) {
  PBRMaterialDesc desc;
  desc.base_color_factor = base_color_factor;
  desc.roughness_factor = roughness_factor;
  desc.metallic_factor = metallic_factor;
  return CreatePBRMaterial(desc);
}

inline Material
CreatePBRRefractionMaterial(const PBRRefractionMaterialDesc &desc) {
  // Refraction uses a deliberately smaller schema than the full opaque PBR
  // material. Populate only parameters consumed by pbr_refraction.leshader so
  // creating the resource does not immediately require a lossy schema
  // migration for the opaque-only texture and occlusion controls.
  Material material;
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                      desc.base.base_color_factor);
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"),
                    desc.base.metallic_factor);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"),
                    desc.base.roughness_factor);
  material.SetInt(leisure::ParameterId::Literal("useIBL"),
                  desc.base.use_ibl ? 1 : 0);
  material.SetVector4(leisure::ParameterId::Literal("refractionTintStrength"),
                      Vec4(desc.refraction_tint, desc.refraction_strength));
  material.SetVector4(leisure::ParameterId::Literal("refractionParams"),
                      Vec4(desc.index_of_refraction, desc.thickness,
                           desc.attenuation_distance,
                           desc.refraction_lod_bias));
  RenderState &state = material.GetRenderState();
  state.render_queue = RenderQueue::Transparent;
  // This screen-space model composites one refracted scene-color sample for
  // the visible entry surface. Rendering back faces as well makes front and
  // back triangles overwrite each other while depth writes are disabled,
  // producing rotation-dependent folds across closed transparent meshes.
  state.cull_mode = CullMode::Back;
  state.depth_write_enable = false;
  // The shader composites surface lighting and transmitted scene color, so
  // alpha blending would apply the background a second time.
  state.blend_enable = false;
  return material;
}

inline Material
CreatePBRScatteringMaterial(const PBRScatteringMaterialDesc &desc) {
  // Scattering shares the compact material schema used by the specialized
  // shader rather than the full opaque PBR texture schema.
  Material material;
  material.SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                      desc.base.base_color_factor);
  material.SetFloat(leisure::ParameterId::Literal("metallicFactor"),
                    desc.base.metallic_factor);
  material.SetFloat(leisure::ParameterId::Literal("roughnessFactor"),
                    desc.base.roughness_factor);
  material.SetInt(leisure::ParameterId::Literal("useIBL"),
                  desc.base.use_ibl ? 1 : 0);
  material.SetVector4(leisure::ParameterId::Literal("scatteringColorStrength"),
                      Vec4(desc.scattering_color, desc.scattering_strength));
  material.SetVector4(leisure::ParameterId::Literal("scatteringParams"),
                      Vec4(desc.scattering_power, desc.scattering_distortion,
                           desc.scattering_wrap, desc.scattering_thickness));
  material.GetRenderState().cull_mode = CullMode::None;
  return material;
}

} // namespace leisure
