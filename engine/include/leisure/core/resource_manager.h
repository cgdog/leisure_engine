#pragma once

#include "leisure/animation/animation.h"
#include "leisure/core/material.h"
#include "leisure/core/gaussian_asset.h"
#include "leisure/core/resource.h"
#include "leisure/core/texture_mip_chain.h"
#include "leisure/core/resource_locator.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_environment.h"
#include <cstdint>
#include <leisure/math/math.h>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct ufbx_scene;
struct ktxTexture2;

namespace tinygltf {
class Model;
struct Image;
struct Primitive;
}

namespace leisure {

class RenderAssetManager;

/** Built-in, engine-provided procedural mesh shapes. */
enum class PrimitiveMeshType : uint8_t {
  Cube,
  Sphere,
  Icosphere,
  Capsule,
  Quad,
  Cylinder,
  Cone,
};

/** Stable serialization/debug name for a built-in primitive. */
std::string_view ToString(PrimitiveMeshType type);
/** Parses the stable serialization name of a built-in primitive. */
std::optional<PrimitiveMeshType> ParsePrimitiveMeshType(std::string_view name);

/** Optional axis-aligned bounds loaded or generated with a resource. */
struct ResourceBounds {
  Vec3 min = Vec3(0.0f);
  Vec3 max = Vec3(0.0f);
  bool valid = false;
};

/** Invalid generational resource slot index. */
inline constexpr uint32_t kInvalidResourceIndex =
    std::numeric_limits<uint32_t>::max();

/** Generational identifier shared by typed resource handles. */
struct ResourceId {
  uint32_t index = kInvalidResourceIndex;
  uint32_t generation = 0;

  bool IsValid() const {
    return index != kInvalidResourceIndex && generation != 0;
  }
};

inline bool operator==(const ResourceId &lhs, const ResourceId &rhs) {
  return lhs.index == rhs.index && lhs.generation == rhs.generation;
}

inline bool operator!=(const ResourceId &lhs, const ResourceId &rhs) {
  return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned Texture. */
struct TextureResourceHandle {
  ResourceId id;

  bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const TextureResourceHandle &lhs,
                       const TextureResourceHandle &rhs) {
  return lhs.id == rhs.id;
}

inline bool operator!=(const TextureResourceHandle &lhs,
                       const TextureResourceHandle &rhs) {
  return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned Mesh. */
struct MeshResourceHandle {
  ResourceId id;

  bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const MeshResourceHandle &lhs,
                       const MeshResourceHandle &rhs) {
  return lhs.id == rhs.id;
}

inline bool operator!=(const MeshResourceHandle &lhs,
                       const MeshResourceHandle &rhs) {
  return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned ModelResource. */
struct ModelResourceHandle {
  ResourceId id;

  bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const ModelResourceHandle &lhs,
                       const ModelResourceHandle &rhs) {
  return lhs.id == rhs.id;
}

inline bool operator!=(const ModelResourceHandle &lhs,
                       const ModelResourceHandle &rhs) {
  return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned EnvironmentMap. */
struct EnvironmentMapResourceHandle {
  ResourceId id;

  bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const EnvironmentMapResourceHandle &lhs,
                       const EnvironmentMapResourceHandle &rhs) {
  return lhs.id == rhs.id;
}

inline bool operator!=(const EnvironmentMapResourceHandle &lhs,
                       const EnvironmentMapResourceHandle &rhs) {
  return !(lhs == rhs);
}

/**
 * @brief Imported texture metadata and upload staging owned by ResourceManager.
 *
 * A loaded texture temporarily owns its RHI texture and sampler until
 * RenderAssetManager transfers them to IRenderer. After that transfer the
 * renderer handle is the only GPU-facing identity; clearing the CPU resource
 * cache cannot invalidate the adopted GPU objects.
 */
class Texture : public Resource {
public:
  struct Info {
    /** Decoded image width, height, and channel count. */
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t channels = 4;
    /** Number of uploaded mip levels, including the base level. */
    uint32_t mip_levels = 1;
  };

  const Info &GetInfo() const { return info_; }

  // Allow ResourceManager to access private members
  friend class ResourceManager;
  friend class RenderAssetManager;

private:
  Info info_;
  std::unique_ptr<IRHITexture> rhi_texture_;
  std::unique_ptr<IRHISampler> rhi_sampler_;
  std::vector<uint8_t> pixel_data_;
  std::vector<TextureMipLevelRGBA8> prepared_mips_;
  TextureMipSemantic mip_semantic_ = TextureMipSemantic::Linear;
};

/**
 * @brief Sub-mesh with material reference (for imported models).
 */
struct SubMesh {
  /** Index/vertex ranges and source material reference. */
  uint32_t index_offset = 0;
  uint32_t index_count = 0;
  uint32_t vertex_offset = 0;
  int32_t material_index = -1; // -1 = no material
  std::string name;
};

/**
 * @brief A mesh instantiation from the imported model scene.
 */
struct ModelMeshInstance {
  /** Source mesh/node/skin indices. */
  uint32_t mesh_index = 0;
  uint32_t node_index = 0;
  int32_t skin_index = -1;
  Mat4 transform = Mat4(1.0f);
  std::string name;
};

/** Missing or invalid external model subresource diagnostic. */
struct ModelSubresourceDiagnostic {
  std::string kind;
  int32_t source_index = -1;
  std::string uri;
  std::string resolved_path;
  std::string detail;
};

/**
 * @brief Mesh/Vertex buffer resource (CPU-side data).
 *
 * Supports both simple meshes and model files with sub-meshes.
 */
class Mesh : public Resource {
public:
  /**
   * @brief Extended vertex structure with tangent for PBR/normal mapping.
   */
  struct Vertex {
    float position[3];
    float normal[3];
    float uv[2];
    float tangent[4]; // xyz = tangent, w = handedness
    uint32_t joints[4] = {0, 0, 0, 0};
    float weights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  };

  /**
   * @brief Converts to MeshData for renderer usage.
   */
  MeshData ToMeshData(uint32_t submesh_index = 0) const {
    MeshData data;
    if (sub_meshes_.empty()) {
      // Simple mesh
      data.vertices.reserve(vertices_.size());
      for (const auto &v : vertices_) {
        leisure::Vertex rhi_vertex;
        rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
        rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
        rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
        rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
        rhi_vertex.tangent =
            Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
        rhi_vertex.joints =
            UVec4(v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
        rhi_vertex.weights =
            Vec4(v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
        data.vertices.push_back(rhi_vertex);
      }
      data.indices = indices_;
    } else {
      // Sub-mesh
      const auto &sm = sub_meshes_[submesh_index];
      data.vertices.reserve(vertices_.size());
      for (const auto &v : vertices_) {
        leisure::Vertex rhi_vertex;
        rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
        rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
        rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
        rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
        rhi_vertex.tangent =
            Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
        rhi_vertex.joints =
            UVec4(v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
        rhi_vertex.weights =
            Vec4(v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
        data.vertices.push_back(rhi_vertex);
      }
      // Copy indices for this sub-mesh
      data.indices.assign(indices_.begin() + sm.index_offset,
                          indices_.begin() + sm.index_offset + sm.index_count);
    }
    return data;
  }

  /** Converts the complete mesh while preserving submesh ranges. */
  MeshData ToMeshDataWithSubmeshes() const {
    MeshData data;
    data.vertices.reserve(vertices_.size());
    for (const auto &v : vertices_) {
      leisure::Vertex rhi_vertex;
      rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
      rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
      rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
      rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
      rhi_vertex.tangent =
          Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
      rhi_vertex.joints =
          UVec4(v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
      rhi_vertex.weights =
          Vec4(v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
      data.vertices.push_back(rhi_vertex);
    }
    data.indices = indices_;

    if (sub_meshes_.empty()) {
      MeshSubmeshRange range;
      range.first_index = 0;
      range.index_count = static_cast<uint32_t>(data.indices.size());
      range.first_vertex = 0;
      range.vertex_count = static_cast<uint32_t>(data.vertices.size());
      data.submeshes.push_back(range);
    } else {
      data.submeshes.reserve(sub_meshes_.size());
      for (const SubMesh &submesh : sub_meshes_) {
        MeshSubmeshRange range;
        range.first_index = submesh.index_offset;
        range.index_count = submesh.index_count;
        range.first_vertex = submesh.vertex_offset;
        range.vertex_count = 0;
        // ResourceManager stores absolute indices, so no indexed draw
        // vertex offset is needed for imported submeshes.
        range.vertex_offset = 0;
        data.submeshes.push_back(range);
      }
    }

    return data;
  }

  /** Returns geometry counts, submesh metadata, and optional bounds. */
  uint32_t GetVertexCount() const {
    return static_cast<uint32_t>(vertices_.size());
  }
  uint32_t GetIndexCount() const {
    return static_cast<uint32_t>(indices_.size());
  }
  uint32_t GetSubMeshCount() const {
    return static_cast<uint32_t>(sub_meshes_.size());
  }
  const std::vector<SubMesh> &GetSubMeshes() const { return sub_meshes_; }
  bool HasBounds() const { return bounds_.valid; }
  const ResourceBounds &GetBounds() const { return bounds_; }
  bool HasSkinningData() const {
    for (const Vertex &vertex : vertices_) {
      if (vertex.weights[0] > 0.0f || vertex.weights[1] > 0.0f ||
          vertex.weights[2] > 0.0f || vertex.weights[3] > 0.0f) {
        return true;
      }
    }
    return false;
  }

  // Allow ResourceManager to access private members
  friend class ResourceManager;

private:
  std::vector<Vertex> vertices_;
  std::vector<uint32_t> indices_;
  std::vector<SubMesh> sub_meshes_;
  ResourceBounds bounds_;
};

/**
 * @brief model resource containing meshes, materials, and textures.
 */
class ModelResource : public Resource {
public:
  /**
   * @brief Gets the meshes loaded from the model file.
   */
  const std::vector<Mesh> &GetMeshes() const { return meshes_; }

  /**
   * @brief Gets the materials loaded from the model file.
   */
  const std::vector<Material> &GetMaterials() const { return materials_; }

  /**
   * @brief Gets the textures loaded from the model file.
   */
  const std::vector<TextureResourceHandle> &GetTextures() const {
    return textures_;
  }

  /**
   * @brief Gets mesh instances and their world transforms from the active
   * scene.
   */
  const std::vector<ModelMeshInstance> &GetMeshInstances() const {
    return mesh_instances_;
  }
  /** Returns hierarchy, roots, skins, animations, and diagnostics. */
  const std::vector<ModelNodeData> &GetNodes() const { return nodes_; }
  const std::vector<uint32_t> &GetSceneRootNodes() const {
    return scene_root_nodes_;
  }
  const std::vector<ModelSkin> &GetSkins() const { return skins_; }
  const std::vector<ModelAnimationClip> &GetAnimations() const {
    return animations_;
  }
  const std::vector<ModelSubresourceDiagnostic> &
  GetSubresourceDiagnostics() const {
    return subresource_diagnostics_;
  }
  bool HasSubresourceDiagnostics() const {
    return !subresource_diagnostics_.empty();
  }
  bool HasBounds() const { return bounds_.valid; }
  const ResourceBounds &GetBounds() const { return bounds_; }

  friend class ResourceManager;

private:
  std::vector<Mesh> meshes_;
  std::vector<Material> materials_;
  std::vector<TextureResourceHandle> textures_;
  std::vector<ModelMeshInstance> mesh_instances_;
  std::vector<ModelNodeData> nodes_;
  std::vector<uint32_t> scene_root_nodes_;
  std::vector<ModelSkin> skins_;
  std::vector<ModelAnimationClip> animations_;
  std::vector<ModelSubresourceDiagnostic> subresource_diagnostics_;
  ResourceBounds bounds_;
};

/**
 * Move-only CPU preparation result for a model load.
 *
 * ResourceManager::PrepareModel may run on a worker thread because it uses an
 * isolated CPU-only staging manager and never touches the destination
 * ResourceManager or an RHI device. CommitPreparedModel consumes the result on
 * the destination manager's owning thread and creates any required GPU
 * textures before publishing the usual ModelResourceHandle.
 */
class PreparedModel {
public:
  PreparedModel() = default;
  ~PreparedModel() = default;
  PreparedModel(PreparedModel &&) noexcept = default;
  PreparedModel &operator=(PreparedModel &&) noexcept = default;
  PreparedModel(const PreparedModel &) = delete;
  PreparedModel &operator=(const PreparedModel &) = delete;

  bool IsValid() const { return model_ && model_->IsLoaded(); }
  const std::string &GetError() const { return error_; }
  const std::string &GetResolvedPath() const { return cache_key_; }
  size_t GetTextureCount() const { return textures_.size(); }
  size_t GetCommittedTextureCount() const { return committed_texture_count_; }

private:
  struct PreparedTexture {
    TextureResourceHandle staging_handle;
    std::string cache_key;
    std::unique_ptr<Texture> texture;
    std::unique_ptr<IRHITextureUpload> upload;
  };

  friend class ResourceManager;
  std::string cache_key_;
  std::string error_;
  std::unique_ptr<ModelResource> model_;
  std::vector<PreparedTexture> textures_;
  std::vector<size_t> model_texture_indices_;
  const class ResourceManager *commit_owner_ = nullptr;
  std::vector<TextureResourceHandle> committed_textures_;
  size_t committed_texture_count_ = 0;
};

enum class PreparedModelCommitStatus : uint8_t {
  InProgress,
  Complete,
  Failed,
};

struct PreparedModelCommitResult {
  PreparedModelCommitStatus status = PreparedModelCommitStatus::Failed;
  ModelResourceHandle model;
  size_t committed_textures = 0;
  size_t total_textures = 0;
  size_t started_uploads = 0;
};

/**
 * @brief Environment map resource containing radiance and baked IBL textures.
 */
class EnvironmentMap : public Resource {
public:
  /** Returns baked environment and split-sum IBL textures. */
  Texture *GetSkybox() { return skybox_.get(); }
  const Texture *GetSkybox() const { return skybox_.get(); }
  Texture *GetIrradiance() { return irradiance_.get(); }
  const Texture *GetIrradiance() const { return irradiance_.get(); }
  Texture *GetPrefiltered() { return prefiltered_.get(); }
  const Texture *GetPrefiltered() const { return prefiltered_.get(); }
  Texture *GetBRDFLUT() { return brdf_lut_.get(); }
  const Texture *GetBRDFLUT() const { return brdf_lut_.get(); }

  friend class ResourceManager;

private:
  uint32_t cube_face_size_ = 0;
  std::unique_ptr<Texture> skybox_;
  std::unique_ptr<Texture> irradiance_;
  std::unique_ptr<Texture> prefiltered_;
  std::unique_ptr<Texture> brdf_lut_;
};

/**
 * @brief Resource manager for loading and caching resources.
 *
 * Handles loading textures from image files, meshes from model files,
 * creating procedural meshes (Cube, Sphere, Quad, Cylinder), and
 * loading model files.
 */
class ResourceManager {
public:
  /**
   * Creates a resource manager that resolves every file through locator.
   *
   * @param device RHI device used for uploads, or nullptr for CPU-only work.
   * @param locator Logical resource locator that must outlive this manager.
   */
  ResourceManager(IRHIDevice *device, const ResourceLocator &locator);
  /** Clears caches and releases every owned resource. */
  ~ResourceManager();

  // Non-copyable
  ResourceManager(const ResourceManager &) = delete;
  ResourceManager &operator=(const ResourceManager &) = delete;

  /**
   * @brief Load or get cached texture from an image file.
   * @param path Logical texture identifier such as `game://textures/a.png`.
   * @return Handle to the ResourceManager-owned texture resource.
   */
  TextureResourceHandle LoadTexture(const std::string &path);
  /**
   * @brief Load or get cached texture from an image file with color-space
   * selection for ordinary 8-bit images.
   */
  TextureResourceHandle LoadTexture(const std::string &path, bool srgb);
  /**
   * Loads an ordinary image with an explicit mip-reduction semantic.
   * NormalMap keeps downsampled tangent-space normals unit length.
   */
  TextureResourceHandle LoadTexture(const std::string &path,
                                    TextureMipSemantic semantic);
  /** Resolves a live typed texture handle, or returns nullptr. */
  Texture *GetTexture(TextureResourceHandle handle);
  const Texture *GetTexture(TextureResourceHandle handle) const;

  struct TextureUploadFormatChoice {
    RHIFormat requested_format = RHIFormat::R8G8B8A8_UNORM;
    RHIFormat selected_format = RHIFormat::R8G8B8A8_UNORM;
    bool supported = false;
    bool used_fallback = false;
  };

  enum class KTX2TranscodeTarget {
    RGBA32,
    ASTC_4x4_RGBA,
    ETC2_RGBA,
    BC7_RGBA,
    BC3_RGBA,
  };

  struct KTX2TranscodeTargetChoice {
    KTX2TranscodeTarget target = KTX2TranscodeTarget::RGBA32;
    const char *name = "RGBA32";
    bool compressed = false;
    bool supported = false;
  };

  /**
   * @brief Builds the cache key used for ordinary texture loads.
   *
   * The path should already be resolved through ResolvePath. The color-space
   * suffix intentionally keeps sRGB and linear views of the same file
   * distinct because they require different GPU formats.
   */
  static std::string BuildTextureCacheKey(const std::string &resolved_path,
                                          bool srgb);
  static std::string BuildTextureCacheKey(const std::string &resolved_path,
                                          TextureMipSemantic semantic);

  /**
   * @brief Selects the GPU format for ordinary 8-bit RGBA texture uploads.
   */
  static TextureUploadFormatChoice
  ChooseTextureUploadFormat(const IRHIDevice *device, bool srgb);

  /**
   * @brief Selects the GPU format for floating-point RGBA texture uploads.
   */
  static TextureUploadFormatChoice
  ChooseFloatTextureUploadFormat(const IRHIDevice *device);

  /**
   * @brief Selects the GPU upload format for a decoded KTX2 file format.
   */
  static TextureUploadFormatChoice
  ChooseKTX2UploadFormat(const IRHIDevice *device,
                         RHIFormat file_format);

  /**
   * @brief Selects a BasisU KTX2 transcode target from typed RHI features.
   */
  static KTX2TranscodeTargetChoice
  ChooseKTX2TranscodeTarget(const IRHIDevice *device);

  /**
   * @brief Load or get cached mesh from file (e.g., OBJ or a supported model
   * format).
   * @param path Path to mesh file. Relative paths are resolved against
   * configured search paths.
   * @return Handle to the ResourceManager-owned mesh resource.
   */
  MeshResourceHandle LoadMesh(const std::string &path);

  /**
   * @brief Load a model from file.
   * @param path Path to a supported model file. Relative paths are
   * resolved against configured search paths.
   * @return Handle to the ResourceManager-owned ModelResource resource.
  */
  ModelResourceHandle LoadModel(const std::string &path);
  /**
   * Parses and decodes a model using isolated CPU-only storage.
   *
   * This call does not read or mutate this manager's caches and does not touch
   * its RHI device, so a worker may call it while the owning thread renders.
   * The ResourceLocator must remain alive and unmodified for the duration.
   */
  PreparedModel PrepareModel(const std::string &path) const;
  /**
   * Starts at most max_texture_uploads prepared texture uploads per call,
   * keeping at most max_pending_uploads tickets in flight per model.
   *
   * Repeated calls must use the same destination manager. The model cache
   * entry is published only after every texture is committed. An asynchronous
   * backend may finish textures on later calls. Polling existing tickets does
   * not consume the new-upload budget. Either limit can be zero to poll and
   * publish existing work without starting any upload.
   */
  PreparedModelCommitResult
  CommitPreparedModelStep(PreparedModel *prepared,
                          size_t max_texture_uploads = 1,
                          size_t max_pending_uploads = 1);
  /**
   * Synchronously consumes a CPU preparation on this manager's owning thread,
   * waits for its texture uploads, publishes cache entries, and returns the
   * ordinary model handle.
   */
  ModelResourceHandle CommitPreparedModel(PreparedModel prepared);
  /** Resolves a live model handle, or returns nullptr. */
  ModelResource *GetModel(ModelResourceHandle handle);
  const ModelResource *GetModel(ModelResourceHandle handle) const;

  /**
   * @brief Create a procedural mesh.
   *
   * Supported names: cube, sphere, icosphere, capsule, quad, cylinder,
   * and cone.
   * @param name Name of the procedural mesh type.
   * @return Handle to the ResourceManager-owned mesh resource.
   */
  MeshResourceHandle CreateProceduralMesh(PrimitiveMeshType type);
  /** Compatibility/serialization boundary. Prefer the strongly typed overload.
   */
  MeshResourceHandle CreateProceduralMesh(std::string_view name);
  /** Resolves a live mesh handle, or returns nullptr. */
  Mesh *GetMesh(MeshResourceHandle handle);
  const Mesh *GetMesh(MeshResourceHandle handle) const;

  /**
   * @brief Load an HDR environment map and generate IBL cube maps.
   *
   * Returns 3 textures: irradiance map, prefiltered environment map, BRDF LUT.
   *
   * @param path Path to the HDR file.
   * @param cube_face_size Size of each cube face (e.g. 256).
   * @param out_irradiance Output non-owning irradiance cube map texture.
   * @param out_prefiltered Output non-owning prefiltered environment cube map
   * texture.
   * @param out_brdf_lut Output non-owning BRDF LUT texture.
   * @return true if successful.
   */
  bool LoadEnvironmentMap(const std::string &path, uint32_t cube_face_size,
                          const Texture *&out_irradiance,
                          const Texture *&out_prefiltered,
                          const Texture *&out_brdf_lut);

  /** Loads/caches and returns an owned environment-map resource. */
  EnvironmentMapResourceHandle LoadEnvironmentMap(const std::string &path,
                                                  uint32_t cube_face_size);
  EnvironmentMap *GetEnvironmentMap(EnvironmentMapResourceHandle handle);
  const EnvironmentMap *
  GetEnvironmentMap(EnvironmentMapResourceHandle handle) const;

  /** Returns the logical resource locator used by this manager. */
  const ResourceLocator &GetResourceLocator() const { return *locator_; }

  /** Resolves a logical identifier without loading its resource. */
  ResourceLocation Locate(std::string_view identifier) const {
    return locator_->Resolve(identifier);
  }
  /** Prepares a strict Gaussian PLY on the calling thread, without GPU access. */
  GaussianLoadResult PrepareGaussianAsset(
      std::string_view identifier, const GaussianImportSettings &settings = {}) const {
    const auto location = Locate(identifier);
    if (!location.IsValid()) return {{}, "Invalid Gaussian resource identifier: " + std::string(identifier)};
    return LoadGaussianPly(location.physical_path, settings);
  }

  /**
   * Resolves a logical identifier to its physical filesystem candidate.
   * Returns an empty path when the identifier is invalid.
   */
  std::filesystem::path ResolvePhysicalPath(std::string_view identifier) const {
    const ResourceLocation location = Locate(identifier);
    return location.IsValid() ? location.physical_path
                              : std::filesystem::path{};
  }

  /**
   * @brief Returns details from the most recent failed load operation.
   */
  const std::string &GetLastError() const { return last_error_; }

  /**
   * @brief Clear all cached resources.
   */
  void ClearCache();

  /**
   * @brief Get statistics about cached resources.
   */
  size_t GetTextureCount() const { return textures_.size(); }
  size_t GetMeshCount() const { return meshes_.size(); }
  size_t GetModelCount() const { return models_.size(); }
  size_t GetEnvironmentMapCount() const { return environment_maps_.size(); }

  /**
   * @brief Gets the RHI device.
   */
  IRHIDevice *GetDevice() const { return device_; }

private:
  std::unique_ptr<IRHISampler> CreateDefaultTextureSampler(uint32_t mip_levels);
  bool UploadRgba8Texture(Texture &texture, const uint8_t *pixels,
                          const std::string &path,
                          TextureMipSemantic semantic);
  std::unique_ptr<EnvironmentMap> BuildEnvironmentMap(
      const std::string &resolved_path, uint32_t cube_face_size,
      RHIEnvironmentIBLBakeResult &bake_result);
  bool AssignPreparedModelTextures(
      ResourceManager &staging,
      const std::vector<TextureResourceHandle> &staged_textures,
      PreparedModel &prepared) const;
  void AppendKhronosAnimationChannels(const tinygltf::Model &gltf,
                                      size_t animation_index,
                                      ModelAnimationClip &clip);
  void ImportFilmboxMeshes(const ufbx_scene *scene,
                           std::vector<Mesh> &meshes);
  void ImportFilmboxSkins(const ufbx_scene *scene,
                          std::vector<ModelSkin> &skins);
  void BindFilmboxNodeMaterialSlots(const ufbx_scene *scene,
                                    std::vector<Mesh> &meshes);
  void AppendKhronosPrimitive(const tinygltf::Model &gltf,
                              const tinygltf::Primitive &prim,
                              size_t mesh_index, size_t primitive_index,
                              Mesh &mesh);

  template <typename T> struct ResourceSlot {
    std::unique_ptr<T> resource;
    uint32_t generation = 0;
  };

  IRHIDevice *device_;
  const ResourceLocator *locator_;
  std::string last_error_;
  bool defer_gpu_uploads_ = false;

  // Resource caches
  std::unordered_map<std::string, TextureResourceHandle> textures_;
  std::unordered_map<std::string, MeshResourceHandle> meshes_;
  struct PrimitiveMeshTypeHash {
    size_t operator()(PrimitiveMeshType type) const noexcept {
      return static_cast<size_t>(type);
    }
  };
  std::unordered_map<PrimitiveMeshType, MeshResourceHandle,
                     PrimitiveMeshTypeHash>
      primitive_meshes_;
  std::vector<ResourceSlot<Texture>> texture_slots_;
  std::vector<ResourceSlot<Mesh>> mesh_slots_;
  std::unordered_map<std::string, ModelResourceHandle> models_;
  std::unordered_map<std::string, EnvironmentMapResourceHandle>
      environment_maps_;
  uint32_t next_resource_generation_ = 1;
  std::vector<ResourceSlot<ModelResource>> model_slots_;
  std::vector<ResourceSlot<EnvironmentMap>> environment_map_slots_;

  // Default sampler
  std::unique_ptr<IRHISampler> default_sampler_;

  // Helper methods
  uint32_t AllocateResourceGeneration();
  TextureResourceHandle StoreTextureResource(const std::string &cache_key,
                                             std::unique_ptr<Texture> texture);
  MeshResourceHandle StoreMeshResource(const std::string &cache_key,
                                       std::unique_ptr<Mesh> mesh);
  ModelResourceHandle StoreModelResource(const std::string &cache_key,
                                         std::unique_ptr<ModelResource> model);
  EnvironmentMapResourceHandle
  StoreEnvironmentMapResource(const std::string &cache_key,
                              std::unique_ptr<EnvironmentMap> environment);
  std::unique_ptr<Texture> LoadTextureFromFile(const std::string &path,
                                               TextureMipSemantic semantic);
  std::unique_ptr<Texture> LoadTextureFromMemory(const uint8_t *data,
                                                 size_t size,
                                                 const std::string &cache_path,
                                                 TextureMipSemantic semantic);
  std::unique_ptr<Texture> LoadEXRTextureFromFile(const std::string &path);
  bool ResolveFloatTextureUploadFormat(const std::string &path,
                                       TextureUploadFormatChoice *out);
  void CreateTextureGpuResources(Texture *texture, RHIFormat format,
                                 const void *upload_pixels);
  std::unique_ptr<Texture> LoadKTX2TextureFromFile(const std::string &path);
  bool ValidateKTX2TextureOrientation(const ktxTexture2 &texture,
                                      const std::string &path);
  bool TranscodeKTX2Texture(ktxTexture2 *texture, const std::string &path);
  bool BuildKTX2TextureData(ktxTexture2 *texture, const std::string &path,
                            RHITextureDataDesc *desc);
  std::unique_ptr<Texture> CreateTextureFromKTX2Data(
      const std::string &path, const RHITextureDataDesc &desc);
  bool ResolveKTX2UploadFormat(uint32_t vk_format, uint32_t base_depth,
                               uint32_t num_faces, uint32_t num_layers,
                               const std::string &path, RHIFormat *format,
                               uint32_t *layer_count);
  enum class PreparedTextureUploadStatus : uint8_t {
    InProgress,
    Complete,
    Failed,
  };
  PreparedTextureUploadStatus
  UploadPreparedTexture(Texture *texture,
                        std::unique_ptr<IRHITextureUpload> *upload);
  std::unique_ptr<Mesh> LoadMeshFromFile(const std::string &path);
  std::unique_ptr<ModelResource>
  ImportFilmboxModel(const std::string &path,
                     const ResourceLocation &source_location);
  std::unique_ptr<ModelResource>
  ImportKhronosModel(const std::string &path,
                     const ResourceLocation &source_location);
  struct KhronosTextureImport;
  void ImportKhronosTextures(const tinygltf::Model &source,
                              const std::string &source_path,
                              const ResourceLocation &source_location,
                              ModelResource *model,
                              KhronosTextureImport *textures);
  std::unique_ptr<Texture> ImportEmbeddedKhronosTexture(
      const tinygltf::Image &image, size_t texture_index,
      const std::string &resolved_path, TextureMipSemantic semantic,
      int32_t image_idx, ModelResource *model);
  void ImportKhronosMaterials(const tinygltf::Model &source,
                               const std::string &source_path,
                               const KhronosTextureImport &textures,
                               ModelResource *model);
  bool ImportKhronosMeshes(const tinygltf::Model &source,
                            const std::string &source_path,
                            ModelResource *model);
  void ImportKhronosSceneNodes(const tinygltf::Model &source,
                               ModelResource *model);
  void ImportKhronosSkins(const tinygltf::Model &source,
                           ModelResource *model);
  void ImportKhronosAnimations(const tinygltf::Model &source,
                                ModelResource *model);
  void ImportKhronosScene(const tinygltf::Model &source,
                          ModelResource *model);
  void ClearLastError() { last_error_.clear(); }
  void SetLastError(std::string message) { last_error_ = std::move(message); }
  std::unique_ptr<Mesh> CreateCube();
  std::unique_ptr<Mesh> CreateSphere();
  std::unique_ptr<Mesh> CreateIcosphere();
  static void AppendIcosphereVertices(const std::vector<Vec3>& positions,
                                      float radius, Mesh* mesh);
  static void AppendSphereVertices(uint32_t segments, uint32_t rings,
                                   float radius, Mesh* mesh);
  static void AppendSphereIndices(uint32_t segments, uint32_t rings,
                                  Mesh* mesh);
  std::unique_ptr<Mesh> CreateCapsule();
  struct CapsuleRing {
    float center_y;
    float angle;
  };
  static std::vector<CapsuleRing>
  BuildCapsuleRings(uint32_t hemisphere_rings, float cylinder_half_height);
  static void AppendCapsuleVertices(const std::vector<CapsuleRing>& rings,
                                    uint32_t segments, float radius,
                                    Mesh* mesh);
  static void AppendCapsuleIndices(size_t ring_count, uint32_t segments,
                                   Mesh* mesh);
  std::unique_ptr<Mesh> CreateQuad();
  std::unique_ptr<Mesh> CreateCylinder();
  void AppendCylinderSide(Mesh &mesh, uint32_t segments, float radius,
                          float half_height);
  void AppendCylinderCap(Mesh &mesh, uint32_t segments, float radius,
                         float half_height, bool top);
  void AppendConeSide(Mesh &mesh, uint32_t segments, float radius,
                       float half_height);
  void AppendConeBaseCap(Mesh &mesh, uint32_t segments, float radius,
                          float half_height);
  std::unique_ptr<Mesh> CreateCone();
};

} // namespace leisure
