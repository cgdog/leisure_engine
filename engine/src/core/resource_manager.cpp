#include "leisure/core/resource_manager.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_environment.h"
#include "leisure/rhi/rhi_device.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <unordered_map>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <spdlog/spdlog.h>

// stb_image from tinygltf bundle
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

// tinygltf
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_NO_INCLUDE_STB_IMAGE
#include "tiny_gltf.h"

namespace leisure {

ResourceManager::ResourceManager(IRHIDevice* device)
    : device_(device) {
    // Create default sampler
    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter = RHISamplerFilter::Linear;
    sampler_desc.mag_filter = RHISamplerFilter::Linear;
    sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
    sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
    sampler_desc.max_anisotropy = 1.0f;
    default_sampler_ = CreateRHISampler(device_, sampler_desc);

    SPDLOG_INFO("ResourceManager initialized");
}

ResourceManager::~ResourceManager() {
    ClearCache();
    default_sampler_.reset();
    SPDLOG_INFO("ResourceManager destroyed");
}

std::shared_ptr<Texture> ResourceManager::LoadTexture(const std::string& path) {
    // Check cache first
    auto it = textures_.find(path);
    if (it != textures_.end()) {
        SPDLOG_DEBUG("Texture cache hit: {}", path);
        return it->second;
    }

    // Load from file
    auto texture = LoadTextureFromFile(path);
    if (texture) {
        textures_[path] = texture;
        SPDLOG_INFO("Texture loaded and cached: {} ({}x{}, {} channels)",
                   path, texture->GetInfo().width, texture->GetInfo().height,
                   texture->GetInfo().channels);
    } else {
        SPDLOG_ERROR("Failed to load texture: {}", path);
    }

    return texture;
}

std::shared_ptr<Mesh> ResourceManager::LoadMesh(const std::string& path) {
    // Check cache first
    auto it = meshes_.find(path);
    if (it != meshes_.end()) {
        SPDLOG_DEBUG("Mesh cache hit: {}", path);
        return it->second;
    }

    // Load from file
    auto mesh = LoadMeshFromFile(path);
    if (mesh) {
        meshes_[path] = mesh;
        SPDLOG_INFO("Mesh loaded and cached: {} ({} vertices, {} indices)",
                   path, mesh->GetVertexCount(), mesh->GetIndexCount());
    } else {
        SPDLOG_ERROR("Failed to load mesh: {}", path);
    }

    return mesh;
}

std::shared_ptr<GLTFModel> ResourceManager::LoadGLTF(const std::string& path) {
    // Check cache first
    auto it = gltf_models_.find(path);
    if (it != gltf_models_.end()) {
        SPDLOG_DEBUG("glTF model cache hit: {}", path);
        return it->second;
    }

    auto model = std::make_shared<GLTFModel>();
    model->path_ = path;

    // Load glTF file
    tinygltf::TinyGLTF loader;

    // Set image loading callback using stb_image (required for embedded images)
    loader.SetImageLoader(
        [](tinygltf::Image* image, const int image_idx, std::string* err,
           std::string* warn, int req_width, int req_height,
           const unsigned char* bytes, int size, void* user_data) -> bool {
            (void)image_idx;
            (void)req_width;
            (void)req_height;
            (void)user_data;
            int w, h, comp;
            unsigned char* data = stbi_load_from_memory(bytes, size, &w, &h, &comp, 0);
            if (!data) {
                if (err) *err = "stbi_load_from_memory failed: " + std::string(stbi_failure_reason());
                return false;
            }
            image->width = w;
            image->height = h;
            image->component = comp;
            image->image.resize(static_cast<size_t>(w) * h * comp);
            memcpy(image->image.data(), data, image->image.size());
            stbi_image_free(data);
            return true;
        },
        nullptr);

    tinygltf::Model gltf;
    std::string err, warn;

    bool success = false;
    std::string ext = path.substr(path.find_last_of('.') + 1);
    if (ext == "glb") {
        success = loader.LoadBinaryFromFile(&gltf, &err, &warn, path);
    } else {
        success = loader.LoadASCIIFromFile(&gltf, &err, &warn, path);
    }

    if (!warn.empty()) {
        SPDLOG_WARN("glTF warning for {}: {}", path, warn);
    }

    if (!err.empty()) {
        SPDLOG_ERROR("glTF error for {}: {}", path, err);
    }

    if (!success) {
        SPDLOG_ERROR("Failed to load glTF: {}", path);
        return nullptr;
    }

    // Get base directory for resolving texture paths
    std::string base_dir = path.substr(0, path.find_last_of("/\\") + 1);

    // ========== Load textures ==========
    std::vector<bool> texture_is_srgb(gltf.textures.size(), false);
    for (const auto& gltf_mat : gltf.materials) {
        auto mark_srgb = [&](const char* name) {
            int tex_idx = -1;
            auto value_it = gltf_mat.values.find(name);
            if (value_it != gltf_mat.values.end()) {
                tex_idx = value_it->second.TextureIndex();
            } else {
                auto additional_it = gltf_mat.additionalValues.find(name);
                if (additional_it != gltf_mat.additionalValues.end()) {
                    tex_idx = additional_it->second.TextureIndex();
                }
            }
            if (tex_idx >= 0 && tex_idx < static_cast<int>(texture_is_srgb.size())) {
                texture_is_srgb[tex_idx] = true;
            }
        };
        mark_srgb("baseColorTexture");
        mark_srgb("emissiveTexture");
    }

    std::vector<int> texture_indices; // gltf image index -> our texture index
    texture_indices.resize(gltf.images.size(), -1);

    for (size_t i = 0; i < gltf.textures.size(); ++i) {
        const auto& gltf_tex = gltf.textures[i];
        int image_idx = gltf_tex.source;

        if (image_idx < 0 || image_idx >= static_cast<int>(gltf.images.size())) {
            SPDLOG_WARN("glTF texture {} has invalid image source", i);
            continue;
        }

        const auto& image = gltf.images[image_idx];

        std::shared_ptr<Texture> texture;
        if (!image.uri.empty() && !image.image.empty()) {
            SPDLOG_WARN("glTF image has both uri and embedded data, using embedded");
        }

        if (!image.image.empty()) {
            // Embedded image — copy data out to ensure pointer stability
            // (image.image is inside tinygltf::Model and may be relocated)
            int width = static_cast<int>(image.width);
            int height = static_cast<int>(image.height);
            int channels = static_cast<int>(image.component);
            if (channels == 0) channels = 4;

            // Always convert to RGBA for GPU upload consistency
            std::vector<uint8_t> pixel_data;
            if (channels == 4) {
                pixel_data.assign(image.image.begin(), image.image.end());
            } else {
                // Expand 1/2/3-channel data to RGBA
                pixel_data.resize(static_cast<size_t>(width) * height * 4, 255);
                for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
                    for (int c = 0; c < channels; ++c) {
                        pixel_data[i * 4 + c] = image.image[i * channels + c];
                    }
                }
            }

            texture = std::make_shared<Texture>();
            texture->path_ = path + "::image_" + std::to_string(image_idx);
            texture->info_.width = static_cast<uint32_t>(width);
            texture->info_.height = static_cast<uint32_t>(height);
            texture->info_.channels = 4;  // Always RGBA on GPU

            // Base-color and emissive textures are sRGB. Normal, metallic-roughness,
            // and occlusion textures store linear data and must not be decoded.
            RHITextureFormat format = texture_is_srgb[i] ?
                RHITextureFormat::R8G8B8A8_SRGB : RHITextureFormat::R8G8B8A8_UNORM;

            texture->rhi_texture_ = CreateRHITexture(
                device_, texture->info_.width, texture->info_.height,
                format, RHITextureUsage::Sampled, pixel_data.data());

            RHISamplerDesc sampler_desc;
            sampler_desc.min_filter = RHISamplerFilter::Linear;
            sampler_desc.mag_filter = RHISamplerFilter::Linear;
            sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
            sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
            sampler_desc.max_anisotropy = 1.0f;
            texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);

            texture->loaded_ = true;
        } else if (!image.uri.empty()) {
            // External image file
            std::string tex_path = base_dir + image.uri;
            texture = LoadTextureFromFile(tex_path, texture_is_srgb[i]);
        }

        if (texture && texture->IsLoaded()) {
            texture_indices[image_idx] = static_cast<int>(model->textures_.size());
            model->textures_.push_back(texture);
            SPDLOG_DEBUG("glTF texture loaded: image[{}] -> texture[{}]",
                        image_idx, model->textures_.size() - 1);
        }
    }

    // Map glTF texture index to our texture index
    std::vector<int> gltf_tex_to_our_tex(gltf.textures.size(), -1);
    for (size_t i = 0; i < gltf.textures.size(); ++i) {
        int image_idx = gltf.textures[i].source;
        if (image_idx >= 0 && image_idx < static_cast<int>(texture_indices.size())) {
            gltf_tex_to_our_tex[i] = texture_indices[image_idx];
        }
    }

    // ========== Load materials ==========
    for (size_t i = 0; i < gltf.materials.size(); ++i) {
        const auto& gltf_mat = gltf.materials[i];
        auto material = std::make_shared<Material>();
        material->path_ = path + "::material_" + std::to_string(i);
        material->name_ = gltf_mat.name.empty() ?
            "material_" + std::to_string(i) : gltf_mat.name;

        glm::vec4 base_color = glm::vec4(1.0f);
        float metallic = 1.0f;
        float roughness = 1.0f;
        float occlusion_strength = 1.0f;
        float emissive_strength = 0.0f;

        // PBR Metallic-Roughness
        if (gltf_mat.values.find("baseColorFactor") != gltf_mat.values.end()) {
            const auto& v = gltf_mat.values.at("baseColorFactor");
            base_color = glm::vec4(
                static_cast<float>(v.ColorFactor()[0]),
                static_cast<float>(v.ColorFactor()[1]),
                static_cast<float>(v.ColorFactor()[2]),
                static_cast<float>(v.ColorFactor()[3]));
        }

        if (gltf_mat.values.find("metallicFactor") != gltf_mat.values.end()) {
            metallic = static_cast<float>(gltf_mat.values.at("metallicFactor").Factor());
        }

        if (gltf_mat.values.find("roughnessFactor") != gltf_mat.values.end()) {
            roughness = static_cast<float>(gltf_mat.values.at("roughnessFactor").Factor());
        }

        // Base color texture
        if (gltf_mat.values.find("baseColorTexture") != gltf_mat.values.end()) {
            int tex_idx = gltf_mat.values.at("baseColorTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    material->SetTexturePath("gAlbedoMap", model->textures_[our_idx]->GetPath());
                    material->SetInt("useAlbedoTexture", 1);
                }
            }
        }

        // Metallic-roughness texture
        if (gltf_mat.values.find("metallicRoughnessTexture") != gltf_mat.values.end()) {
            int tex_idx = gltf_mat.values.at("metallicRoughnessTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    material->SetTexturePath("gMetallicRoughnessMap", model->textures_[our_idx]->GetPath());
                    material->SetInt("useMetallicRoughnessTexture", 1);
                }
            }
        }

        // Normal texture
        if (gltf_mat.additionalValues.find("normalTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("normalTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    material->SetTexturePath("gNormalMap", model->textures_[our_idx]->GetPath());
                    material->SetInt("useNormalTexture", 1);
                }
            }
        }

        // Occlusion texture
        if (gltf_mat.additionalValues.find("occlusionTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("occlusionTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    material->SetTexturePath("gOcclusionMap", model->textures_[our_idx]->GetPath());
                    material->SetInt("useOcclusionTexture", 1);
                }
            }
        }

        // Emissive texture
        if (gltf_mat.additionalValues.find("emissiveTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("emissiveTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    material->SetTexturePath("gEmissiveMap", model->textures_[our_idx]->GetPath());
                    material->SetInt("useEmissiveTexture", 1);
                }
            }
        }

        // Emissive factor
        if (gltf_mat.additionalValues.find("emissiveFactor") != gltf_mat.additionalValues.end()) {
            const auto& v = gltf_mat.additionalValues.at("emissiveFactor");
            glm::vec3 emissive_factor = glm::vec3(
                static_cast<float>(v.ColorFactor()[0]),
                static_cast<float>(v.ColorFactor()[1]),
                static_cast<float>(v.ColorFactor()[2]));
            emissive_strength = std::max(emissive_factor.r, std::max(emissive_factor.g, emissive_factor.b));
        }

        material->SetVector4("baseColorFactor", base_color);
        material->SetFloat("metallicFactor", metallic);
        material->SetFloat("roughnessFactor", roughness);
        material->SetFloat("occlusionStrength", occlusion_strength);
        material->SetFloat("emissiveStrength", emissive_strength);
        material->SetFloat("iblIntensity", 1.0f);
        material->SetInt("useIBL", 0);

        material->loaded_ = true;
        model->materials_.push_back(material);
        SPDLOG_DEBUG("glTF material loaded: {}", material->name_);
    }

    // ========== Load meshes ==========
    for (size_t mi = 0; mi < gltf.meshes.size(); ++mi) {
        const auto& gltf_mesh = gltf.meshes[mi];
        auto mesh = std::make_shared<Mesh>();
        mesh->path_ = path + "::mesh_" + std::to_string(mi);

        // Collect all vertices and indices across primitives
        for (size_t pi = 0; pi < gltf_mesh.primitives.size(); ++pi) {
            const auto& prim = gltf_mesh.primitives[pi];

            SubMesh submesh;
            submesh.name = gltf_mesh.name.empty() ?
                "prim_" + std::to_string(pi) : gltf_mesh.name + "_" + std::to_string(pi);
            submesh.index_offset = static_cast<uint32_t>(mesh->indices_.size());
            submesh.material_index = prim.material;

            auto get_byte_stride = [](const tinygltf::Accessor& accessor,
                                      const tinygltf::BufferView& buffer_view,
                                      size_t fallback) -> size_t {
                int stride = accessor.ByteStride(buffer_view);
                return stride > 0 ? static_cast<size_t>(stride) : fallback;
            };

            // Get accessors
            const uint8_t* pos_data = nullptr;
            const uint8_t* normal_data = nullptr;
            const uint8_t* uv_data = nullptr;
            const uint8_t* tangent_data = nullptr;
            size_t pos_stride = 3 * sizeof(float);
            size_t normal_stride = 3 * sizeof(float);
            size_t uv_stride = 2 * sizeof(float);
            size_t tangent_stride = 4 * sizeof(float);
            uint32_t vertex_count = 0;

            // Position (required)
            {
                auto it = prim.attributes.find("POSITION");
                if (it == prim.attributes.end()) {
                    SPDLOG_WARN("glTF primitive missing POSITION attribute, skipping");
                    continue;
                }
                const auto& acc = gltf.accessors[it->second];
                const auto& bv = gltf.bufferViews[acc.bufferView];
                const auto& buf = gltf.buffers[bv.buffer];
                pos_data = buf.data.data() + bv.byteOffset + acc.byteOffset;
                pos_stride = get_byte_stride(acc, bv, 3 * sizeof(float));
                vertex_count = static_cast<uint32_t>(acc.count);
            }

            // Normal (optional)
            {
                auto it = prim.attributes.find("NORMAL");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    normal_data = buf.data.data() + bv.byteOffset + acc.byteOffset;
                    normal_stride = get_byte_stride(acc, bv, 3 * sizeof(float));
                }
            }

            // Texcoord (optional)
            {
                auto it = prim.attributes.find("TEXCOORD_0");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    uv_data = buf.data.data() + bv.byteOffset + acc.byteOffset;
                    uv_stride = get_byte_stride(acc, bv, 2 * sizeof(float));
                }
            }

            // Tangent (optional)
            {
                auto it = prim.attributes.find("TANGENT");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    tangent_data = buf.data.data() + bv.byteOffset + acc.byteOffset;
                    tangent_stride = get_byte_stride(acc, bv, 4 * sizeof(float));
                }
            }

            // Build vertices
            uint32_t base_vertex = static_cast<uint32_t>(mesh->vertices_.size());
            for (uint32_t v = 0; v < vertex_count; ++v) {
                Mesh::Vertex vertex{};

                // Position
                if (pos_data) {
                    const float* position = reinterpret_cast<const float*>(pos_data + v * pos_stride);
                    vertex.position[0] = position[0];
                    vertex.position[1] = position[1];
                    vertex.position[2] = position[2];
                }

                // Normal
                if (normal_data) {
                    const float* normal = reinterpret_cast<const float*>(normal_data + v * normal_stride);
                    vertex.normal[0] = normal[0];
                    vertex.normal[1] = normal[1];
                    vertex.normal[2] = normal[2];
                } else {
                    vertex.normal[0] = 0.0f;
                    vertex.normal[1] = 1.0f;
                    vertex.normal[2] = 0.0f;
                }

                // Texcoord
                if (uv_data) {
                    const float* uv = reinterpret_cast<const float*>(uv_data + v * uv_stride);
                    vertex.uv[0] = uv[0];
                    vertex.uv[1] = uv[1];
                }

                // Tangent
                if (tangent_data) {
                    const float* tangent = reinterpret_cast<const float*>(tangent_data + v * tangent_stride);
                    vertex.tangent[0] = tangent[0];
                    vertex.tangent[1] = tangent[1];
                    vertex.tangent[2] = tangent[2];
                    vertex.tangent[3] = tangent[3];
                } else {
                    // Generate default tangent
                    vertex.tangent[0] = 1.0f;
                    vertex.tangent[1] = 0.0f;
                    vertex.tangent[2] = 0.0f;
                    vertex.tangent[3] = 1.0f;
                }

                mesh->vertices_.push_back(vertex);
            }

            // Indices
            if (prim.indices >= 0) {
                const auto& idx_acc = gltf.accessors[prim.indices];
                const auto& idx_bv = gltf.bufferViews[idx_acc.bufferView];
                const auto& idx_buf = gltf.buffers[idx_bv.buffer];

                uint32_t idx_count = static_cast<uint32_t>(idx_acc.count);
                const uint8_t* idx_base = idx_buf.data.data() + idx_bv.byteOffset + idx_acc.byteOffset;
                size_t idx_component_size =
                    idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT ? sizeof(uint32_t) :
                    idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT ? sizeof(uint16_t) :
                    sizeof(uint8_t);
                size_t idx_stride = get_byte_stride(idx_acc, idx_bv, idx_component_size);

                if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        const auto* idx_data = reinterpret_cast<const uint16_t*>(idx_base + i * idx_stride);
                        mesh->indices_.push_back(static_cast<uint32_t>(*idx_data) + base_vertex);
                    }
                } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        const auto* idx_data = reinterpret_cast<const uint32_t*>(idx_base + i * idx_stride);
                        mesh->indices_.push_back(*idx_data + base_vertex);
                    }
                } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        const auto* idx_data = reinterpret_cast<const uint8_t*>(idx_base + i * idx_stride);
                        mesh->indices_.push_back(static_cast<uint32_t>(*idx_data) + base_vertex);
                    }
                }

                submesh.index_count = idx_count;
            } else {
                // Non-indexed: generate sequential indices
                uint32_t count = vertex_count;
                for (uint32_t i = 0; i < count; ++i) {
                    mesh->indices_.push_back(base_vertex + i);
                }
                submesh.index_count = count;
            }

            // If no tangent data, compute tangents from position/normal/uv
            if (!tangent_data && uv_data && normal_data) {
                // Accumulate tangents per vertex
                std::vector<glm::vec3> tan_accum(vertex_count, glm::vec3(0.0f));
                std::vector<glm::vec3> btan_accum(vertex_count, glm::vec3(0.0f));

                uint32_t idx_count = submesh.index_count;
                uint32_t idx_begin = mesh->indices_.size() - idx_count;
                for (uint32_t i = idx_begin; i < mesh->indices_.size(); i += 3) {
                    uint32_t i0 = mesh->indices_[i] - base_vertex;
                    uint32_t i1 = mesh->indices_[i + 1] - base_vertex;
                    uint32_t i2 = mesh->indices_[i + 2] - base_vertex;

                    const auto& v0 = mesh->vertices_[base_vertex + i0];
                    const auto& v1 = mesh->vertices_[base_vertex + i1];
                    const auto& v2 = mesh->vertices_[base_vertex + i2];

                    glm::vec3 p0(v0.position[0], v0.position[1], v0.position[2]);
                    glm::vec3 p1(v1.position[0], v1.position[1], v1.position[2]);
                    glm::vec3 p2(v2.position[0], v2.position[1], v2.position[2]);

                    glm::vec2 uv0(v0.uv[0], v0.uv[1]);
                    glm::vec2 uv1(v1.uv[0], v1.uv[1]);
                    glm::vec2 uv2(v2.uv[0], v2.uv[1]);

                    glm::vec3 e1 = p1 - p0;
                    glm::vec3 e2 = p2 - p0;
                    float du1 = uv1.x - uv0.x;
                    float dv1 = uv1.y - uv0.y;
                    float du2 = uv2.x - uv0.x;
                    float dv2 = uv2.y - uv0.y;

                    float inv_det = 1.0f / (du1 * dv2 - du2 * dv1);
                    if (!std::isfinite(inv_det)) inv_det = 1.0f;

                    glm::vec3 T = (e1 * dv2 - e2 * dv1) * inv_det;
                    glm::vec3 B = (e2 * du1 - e1 * du2) * inv_det;

                    tan_accum[i0] += T;
                    tan_accum[i1] += T;
                    tan_accum[i2] += T;
                    btan_accum[i0] += B;
                    btan_accum[i1] += B;
                    btan_accum[i2] += B;
                }

                // Orthogonalize and store
                for (uint32_t v = 0; v < vertex_count; ++v) {
                    auto& vert = mesh->vertices_[base_vertex + v];
                    glm::vec3 N(vert.normal[0], vert.normal[1], vert.normal[2]);

                    glm::vec3 T = tan_accum[v];
                    if (glm::length(T) < 0.0001f) {
                        T = (std::abs(N.x) < 0.9f) ? glm::vec3(1, 0, 0) : glm::vec3(0, 0, 1);
                    }
                    // Gram-Schmidt orthogonalize
                    T = glm::normalize(T - N * glm::dot(N, T));

                    // Determine handedness
                    float handedness = (glm::dot(glm::cross(N, T), btan_accum[v]) < 0.0f) ? -1.0f : 1.0f;

                    vert.tangent[0] = T.x;
                    vert.tangent[1] = T.y;
                    vert.tangent[2] = T.z;
                    vert.tangent[3] = handedness;
                }

                SPDLOG_DEBUG("Generated tangents for mesh {} primitive ({} vertices)", mi, vertex_count);
            }

            submesh.vertex_offset = base_vertex;
            mesh->sub_meshes_.push_back(submesh);
        }

        mesh->loaded_ = true;
        model->meshes_.push_back(mesh);
        SPDLOG_INFO("glTF mesh loaded: {} ({} vertices, {} indices, {} primitives)",
                   gltf_mesh.name.empty() ? "mesh_" + std::to_string(mi) : gltf_mesh.name,
                   mesh->GetVertexCount(), mesh->GetIndexCount(), mesh->sub_meshes_.size());
    }

    if (model->meshes_.empty()) {
        SPDLOG_ERROR("glTF model has no meshes: {}", path);
        return nullptr;
    }

    auto get_node_transform = [](const tinygltf::Node& node) {
        if (node.matrix.size() == 16) {
            glm::mat4 transform(1.0f);
            for (size_t column = 0; column < 4; ++column) {
                for (size_t row = 0; row < 4; ++row) {
                    transform[column][row] =
                        static_cast<float>(node.matrix[column * 4 + row]);
                }
            }
            return transform;
        }

        glm::vec3 translation(0.0f);
        if (node.translation.size() == 3) {
            translation = glm::vec3(
                static_cast<float>(node.translation[0]),
                static_cast<float>(node.translation[1]),
                static_cast<float>(node.translation[2]));
        }

        glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
        if (node.rotation.size() == 4) {
            rotation = glm::quat(
                static_cast<float>(node.rotation[3]),
                static_cast<float>(node.rotation[0]),
                static_cast<float>(node.rotation[1]),
                static_cast<float>(node.rotation[2]));
        }

        glm::vec3 scale(1.0f);
        if (node.scale.size() == 3) {
            scale = glm::vec3(
                static_cast<float>(node.scale[0]),
                static_cast<float>(node.scale[1]),
                static_cast<float>(node.scale[2]));
        }

        return glm::translate(glm::mat4(1.0f), translation) *
               glm::mat4_cast(rotation) *
               glm::scale(glm::mat4(1.0f), scale);
    };

    std::function<void(int, const glm::mat4&)> collect_mesh_instances;
    collect_mesh_instances = [&](int node_index, const glm::mat4& parent_transform) {
        if (node_index < 0 || node_index >= static_cast<int>(gltf.nodes.size())) {
            return;
        }

        const tinygltf::Node& node = gltf.nodes[node_index];
        const glm::mat4 world_transform = parent_transform * get_node_transform(node);
        if (node.mesh >= 0 && node.mesh < static_cast<int>(model->meshes_.size())) {
            GLTFMeshInstance instance;
            instance.mesh_index = static_cast<uint32_t>(node.mesh);
            instance.transform = world_transform;
            instance.name = node.name.empty() ?
                "node_" + std::to_string(node_index) : node.name;
            model->mesh_instances_.push_back(std::move(instance));
        }

        for (int child_index : node.children) {
            collect_mesh_instances(child_index, world_transform);
        }
    };

    int scene_index = gltf.defaultScene;
    if (scene_index < 0 && !gltf.scenes.empty()) {
        scene_index = 0;
    }
    if (scene_index >= 0 && scene_index < static_cast<int>(gltf.scenes.size())) {
        for (int root_node : gltf.scenes[scene_index].nodes) {
            collect_mesh_instances(root_node, glm::mat4(1.0f));
        }
    }

    if (model->mesh_instances_.empty()) {
        for (size_t mesh_index = 0; mesh_index < model->meshes_.size(); ++mesh_index) {
            GLTFMeshInstance instance;
            instance.mesh_index = static_cast<uint32_t>(mesh_index);
            instance.name = "mesh_" + std::to_string(mesh_index);
            model->mesh_instances_.push_back(std::move(instance));
        }
    }

    model->loaded_ = true;
    gltf_models_[path] = model;
    SPDLOG_INFO("glTF model loaded: {} ({} meshes, {} instances, {} materials, {} textures)",
               path, model->meshes_.size(), model->mesh_instances_.size(),
               model->materials_.size(), model->textures_.size());

    return model;
}

std::shared_ptr<Mesh> ResourceManager::CreateProceduralMesh(const std::string& name) {
    // Check cache first
    auto it = meshes_.find(name);
    if (it != meshes_.end()) {
        SPDLOG_DEBUG("Procedural mesh cache hit: {}", name);
        return it->second;
    }

    std::shared_ptr<Mesh> mesh;

    if (name == "cube") {
        mesh = CreateCube();
    } else if (name == "sphere") {
        mesh = CreateSphere();
    } else if (name == "icosphere") {
        mesh = CreateIcosphere();
    } else if (name == "quad") {
        mesh = CreateQuad();
    } else if (name == "cylinder") {
        mesh = CreateCylinder();
    } else if (name == "cone") {
        mesh = CreateCone();
    } else {
        SPDLOG_WARN("Unknown procedural mesh type: {}", name);
        return nullptr;
    }

    if (mesh) {
        meshes_[name] = mesh;
        SPDLOG_INFO("Procedural mesh created: {} ({} vertices, {} indices)",
                   name, mesh->GetVertexCount(), mesh->GetIndexCount());
    }

    return mesh;
}

void ResourceManager::ClearCache() {
    textures_.clear();
    meshes_.clear();
    gltf_models_.clear();
    environment_maps_.clear();
    SPDLOG_INFO("Resource cache cleared");
}

// ========== IBL Environment Map Loading ==========

bool ResourceManager::LoadEnvironmentMap(const std::string& path, uint32_t cube_face_size,
                                         std::shared_ptr<Texture>& out_irradiance,
                                         std::shared_ptr<Texture>& out_prefiltered,
                                         std::shared_ptr<Texture>& out_brdf_lut) {
    auto environment = LoadEnvironmentMap(path, cube_face_size);
    if (!environment || !environment->IsLoaded()) {
        return false;
    }

    out_irradiance = environment->GetIrradiance();
    out_prefiltered = environment->GetPrefiltered();
    out_brdf_lut = environment->GetBRDFLUT();
    return out_irradiance && out_prefiltered && out_brdf_lut;
}

std::shared_ptr<EnvironmentMap> ResourceManager::LoadEnvironmentMap(const std::string& path,
                                                                    uint32_t cube_face_size) {
    const std::string cache_key = path + "::" + std::to_string(cube_face_size);
    auto cached = environment_maps_.find(cache_key);
    if (cached != environment_maps_.end()) {
        SPDLOG_DEBUG("Environment map cache hit: {}", cache_key);
        return cached->second;
    }

    SPDLOG_INFO("Loading HDR environment map: {} (cube face size={})", path, cube_face_size);

    int hdr_width, hdr_height, hdr_channels;
    float* hdr_data = stbi_loadf(path.c_str(), &hdr_width, &hdr_height, &hdr_channels, 4);
    if (!hdr_data) {
        SPDLOG_ERROR("Failed to load HDR: {} - {}", path, stbi_failure_reason());
        return nullptr;
    }
    SPDLOG_INFO("HDR loaded: {}x{}, {} channels", hdr_width, hdr_height, hdr_channels);

    RHIEnvironmentIBLBakeResult bake_result;
    bool baked = BakeEnvironmentIBL(device_, path, hdr_data, hdr_width, hdr_height,
                                    cube_face_size, &bake_result);
    stbi_image_free(hdr_data);
    if (!baked) {
        SPDLOG_ERROR("Failed to bake IBL textures on GPU: {}", path);
        return nullptr;
    }

    auto skybox_texture = std::make_shared<Texture>();
    skybox_texture->path_ = path + "::skybox";
    skybox_texture->info_.width = bake_result.skybox_size;
    skybox_texture->info_.height = bake_result.skybox_size;
    skybox_texture->info_.channels = 4;
    skybox_texture->rhi_texture_ = std::move(bake_result.skybox_texture);
    skybox_texture->rhi_sampler_ = std::move(bake_result.skybox_sampler);
    skybox_texture->loaded_ = true;

    auto irradiance_texture = std::make_shared<Texture>();
    irradiance_texture->path_ = path + "::irradiance";
    irradiance_texture->info_.width = bake_result.irradiance_size;
    irradiance_texture->info_.height = bake_result.irradiance_size;
    irradiance_texture->info_.channels = 4;
    irradiance_texture->rhi_texture_ = std::move(bake_result.irradiance_texture);
    irradiance_texture->rhi_sampler_ = std::move(bake_result.irradiance_sampler);
    irradiance_texture->loaded_ = true;

    auto prefiltered_texture = std::make_shared<Texture>();
    prefiltered_texture->path_ = path + "::prefiltered";
    prefiltered_texture->info_.width = bake_result.prefiltered_size;
    prefiltered_texture->info_.height = bake_result.prefiltered_size;
    prefiltered_texture->info_.channels = 4;
    prefiltered_texture->rhi_texture_ = std::move(bake_result.prefiltered_texture);
    prefiltered_texture->rhi_sampler_ = std::move(bake_result.prefiltered_sampler);
    prefiltered_texture->loaded_ = true;

    auto lut_texture = std::make_shared<Texture>();
    lut_texture->path_ = path + "::brdf_lut";
    lut_texture->info_.width = bake_result.brdf_lut_size;
    lut_texture->info_.height = bake_result.brdf_lut_size;
    lut_texture->info_.channels = 2;
    lut_texture->rhi_texture_ = std::move(bake_result.brdf_lut_texture);
    lut_texture->rhi_sampler_ = std::move(bake_result.brdf_lut_sampler);
    lut_texture->loaded_ = true;

    auto environment = std::make_shared<EnvironmentMap>();
    environment->path_ = path;
    environment->cube_face_size_ = cube_face_size;
    environment->skybox_ = skybox_texture;
    environment->irradiance_ = irradiance_texture;
    environment->prefiltered_ = prefiltered_texture;
    environment->brdf_lut_ = lut_texture;
    environment->loaded_ = true;

    environment_maps_[cache_key] = environment;

    SPDLOG_INFO("Environment map loaded and IBL textures generated successfully on GPU");
    return environment;
}

// Private implementation methods

std::shared_ptr<Texture> ResourceManager::LoadTextureFromFile(const std::string& path, bool srgb) {
    int width = 0, height = 0, channels = 0;

    // Load image using stb_image
    stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);  // Force RGBA
    if (!pixels) {
        SPDLOG_ERROR("Failed to load image: {} - {}", path, stbi_failure_reason());
        return nullptr;
    }

    auto texture = std::make_shared<Texture>();
    texture->path_ = path;
    texture->info_.width = static_cast<uint32_t>(width);
    texture->info_.height = static_cast<uint32_t>(height);
    texture->info_.channels = 4;  // We forced RGBA

    // Create GPU texture
    texture->rhi_texture_ = CreateRHITexture(
        device_,
        texture->info_.width,
        texture->info_.height,
        srgb ? RHITextureFormat::R8G8B8A8_SRGB : RHITextureFormat::R8G8B8A8_UNORM,
        RHITextureUsage::Sampled,
        pixels
    );

    // Create a sampler for this texture
    RHISamplerDesc sampler_desc;
    sampler_desc.min_filter = RHISamplerFilter::Linear;
    sampler_desc.mag_filter = RHISamplerFilter::Linear;
    sampler_desc.address_mode_u = RHISamplerAddressMode::Repeat;
    sampler_desc.address_mode_v = RHISamplerAddressMode::Repeat;
    sampler_desc.max_anisotropy = 1.0f;
    texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);

    stbi_image_free(pixels);
    texture->loaded_ = true;

    return texture;
}

std::shared_ptr<Mesh> ResourceManager::LoadMeshFromFile(const std::string& path) {
    // For OBJ/glTF files, we now delegate to LoadGLTF for .gltf/.glb files
    std::string ext = path.substr(path.find_last_of('.') + 1);
    if (ext == "gltf" || ext == "glb") {
        auto model = LoadGLTF(path);
        if (model && !model->GetMeshes().empty()) {
            return model->GetMeshes()[0];
        }
    }

    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = path;
    mesh->loaded_ = false;
    SPDLOG_WARN("Mesh file loading not supported for: {}", path);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateCube() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:cube";

    mesh->vertices_ = {
        // Front face (z+)
        {{-0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f, -0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f,  0.5f}, { 0.0f,  0.0f,  1.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        // Back face (z-)
        {{ 0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{-0.5f, -0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{-0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  0.0f, -1.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        // Left face (x-)
        {{-0.5f, -0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f, 1.0f}},
        {{-0.5f, -0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, -1.0f, 1.0f}},
        {{-0.5f,  0.5f,  0.5f}, {-1.0f,  0.0f,  0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, -1.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, {-1.0f,  0.0f,  0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, -1.0f, 1.0f}},
        // Right face (x+)
        {{ 0.5f, -0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
        {{ 0.5f, -0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 1.0f,  0.0f,  0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 1.0f,  0.0f,  0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}},
        // Top face (y+)
        {{-0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f,  0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, { 0.0f,  1.0f,  0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        // Bottom face (y-)
        {{-0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{ 0.5f, -0.5f, -0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{ 0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
        {{-0.5f, -0.5f,  0.5f}, { 0.0f, -1.0f,  0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f, -1.0f}},
    };

    mesh->indices_ = {
        0,1,2, 2,3,0,    // Front
        4,5,6, 6,7,4,    // Back
        8,9,10, 10,11,8, // Left
        12,13,14, 14,15,12, // Right
        16,17,18, 18,19,16, // Top
        20,21,22, 22,23,20  // Bottom
    };

    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateSphere() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:sphere";

    const uint32_t segments = 32;
    const uint32_t rings = 16;
    const float radius = 0.5f;

    // Generate vertices
    for (uint32_t ring = 0; ring <= rings; ++ring) {
        float phi = static_cast<float>(ring) / rings * 3.14159265f;
        float y = std::cos(phi) * radius;
        float ring_radius = std::sin(phi) * radius;

        for (uint32_t seg = 0; seg <= segments; ++seg) {
            float theta = static_cast<float>(seg) / segments * 2.0f * 3.14159265f;
            float x = std::cos(theta) * ring_radius;
            float z = std::sin(theta) * ring_radius;

            Mesh::Vertex v;
            v.position[0] = x;
            v.position[1] = y;
            v.position[2] = z;
            v.normal[0] = x / radius;
            v.normal[1] = y / radius;
            v.normal[2] = z / radius;
            v.uv[0] = static_cast<float>(seg) / segments;
            v.uv[1] = static_cast<float>(ring) / rings;
            v.tangent[0] = -std::sin(theta);
            v.tangent[1] = 0.0f;
            v.tangent[2] = std::cos(theta);
            v.tangent[3] = 1.0f;

            mesh->vertices_.push_back(v);
        }
    }

    // Generate indices
    for (uint32_t ring = 0; ring < rings; ++ring) {
        for (uint32_t seg = 0; seg < segments; ++seg) {
            uint32_t current = ring * (segments + 1) + seg;
            uint32_t next = current + segments + 1;

            mesh->indices_.push_back(current);
            mesh->indices_.push_back(next);
            mesh->indices_.push_back(current + 1);

            mesh->indices_.push_back(current + 1);
            mesh->indices_.push_back(next);
            mesh->indices_.push_back(next + 1);
        }
    }

    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateIcosphere() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:icosphere";

    const uint32_t subdivisions = 3;
    const float radius = 0.5f;

    const float X = 0.525731112119133606f;
    const float Z = 0.850650808352039932f;

    std::vector<glm::vec3> positions = {
        {-X, 0.0f, Z}, {X, 0.0f, Z}, {-X, 0.0f, -Z}, {X, 0.0f, -Z},
        {0.0f, Z, X}, {0.0f, Z, -X}, {0.0f, -Z, X}, {0.0f, -Z, -X},
        {Z, X, 0.0f}, {-Z, X, 0.0f}, {Z, -X, 0.0f}, {-Z, -X, 0.0f}
    };

    std::vector<glm::uvec3> faces = {
        {0, 4, 1}, {0, 9, 4}, {9, 5, 4}, {4, 5, 8}, {4, 8, 1},
        {8, 10, 1}, {8, 3, 10}, {5, 3, 8}, {5, 2, 3}, {2, 7, 3},
        {7, 10, 3}, {7, 6, 10}, {7, 11, 6}, {11, 0, 6}, {0, 1, 6},
        {6, 1, 10}, {9, 0, 11}, {9, 11, 2}, {9, 2, 5}, {7, 2, 11}
    };

    std::unordered_map<uint64_t, uint32_t> edge_midpoints;

    auto get_midpoint = [&](uint32_t a, uint32_t b) -> uint32_t {
        uint64_t key = (static_cast<uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
        auto it = edge_midpoints.find(key);
        if (it != edge_midpoints.end()) return it->second;

        glm::vec3 mid = glm::normalize((positions[a] + positions[b]) * 0.5f);
        uint32_t idx = static_cast<uint32_t>(positions.size());
        positions.push_back(mid);
        edge_midpoints[key] = idx;
        return idx;
    };

    for (uint32_t s = 0; s < subdivisions; ++s) {
        std::vector<glm::uvec3> new_faces;
        for (const auto& f : faces) {
            uint32_t m01 = get_midpoint(f.x, f.y);
            uint32_t m12 = get_midpoint(f.y, f.z);
            uint32_t m20 = get_midpoint(f.z, f.x);

            new_faces.push_back({f.x, m01, m20});
            new_faces.push_back({f.y, m12, m01});
            new_faces.push_back({f.z, m20, m12});
            new_faces.push_back({m01, m12, m20});
        }
        faces = std::move(new_faces);
    }

    for (const auto& p : positions) {
        glm::vec3 n = glm::normalize(p);
        Mesh::Vertex v;
        v.position[0] = n.x * radius;
        v.position[1] = n.y * radius;
        v.position[2] = n.z * radius;
        v.normal[0] = n.x;
        v.normal[1] = n.y;
        v.normal[2] = n.z;

        float theta = std::atan2(n.z, n.x);
        float phi = std::asin(n.y);
        v.uv[0] = (theta / (2.0f * 3.14159265f)) + 0.5f;
        v.uv[1] = phi / 3.14159265f + 0.5f;

        v.tangent[0] = -std::sin(theta);
        v.tangent[1] = 0.0f;
        v.tangent[2] = std::cos(theta);
        v.tangent[3] = 1.0f;

        mesh->vertices_.push_back(v);
    }

    for (const auto& f : faces) {
        mesh->indices_.push_back(f.x);
        mesh->indices_.push_back(f.y);
        mesh->indices_.push_back(f.z);
    }

    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateQuad() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:quad";

    mesh->vertices_ = {
        {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f}},
    };

    mesh->indices_ = {0, 1, 2, 2, 3, 0};

    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateCylinder() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:cylinder";

    const uint32_t segments = 32;
    const float radius = 0.5f;
    const float half_height = 0.5f;

    for (uint32_t i = 0; i <= segments; ++i) {
        float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;
        float u = static_cast<float>(i) / segments;

        Mesh::Vertex v_bottom;
        v_bottom.position[0] = x;
        v_bottom.position[1] = -half_height;
        v_bottom.position[2] = z;
        v_bottom.normal[0] = x / radius;
        v_bottom.normal[1] = 0.0f;
        v_bottom.normal[2] = z / radius;
        v_bottom.uv[0] = u;
        v_bottom.uv[1] = 0.0f;
        v_bottom.tangent[0] = -z / radius;
        v_bottom.tangent[1] = 0.0f;
        v_bottom.tangent[2] = x / radius;
        v_bottom.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v_bottom);

        Mesh::Vertex v_top;
        v_top.position[0] = x;
        v_top.position[1] = half_height;
        v_top.position[2] = z;
        v_top.normal[0] = x / radius;
        v_top.normal[1] = 0.0f;
        v_top.normal[2] = z / radius;
        v_top.uv[0] = u;
        v_top.uv[1] = 1.0f;
        v_top.tangent[0] = -z / radius;
        v_top.tangent[1] = 0.0f;
        v_top.tangent[2] = x / radius;
        v_top.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v_top);
    }

    for (uint32_t i = 0; i < segments; ++i) {
        uint32_t bl = i * 2;
        uint32_t tl = i * 2 + 1;
        uint32_t br = (i + 1) * 2;
        uint32_t tr = (i + 1) * 2 + 1;

        mesh->indices_.push_back(bl);
        mesh->indices_.push_back(br);
        mesh->indices_.push_back(tl);

        mesh->indices_.push_back(tl);
        mesh->indices_.push_back(br);
        mesh->indices_.push_back(tr);
    }

    // Top cap
    uint32_t top_center_idx = static_cast<uint32_t>(mesh->vertices_.size());
    {
        Mesh::Vertex v;
        v.position[0] = 0.0f; v.position[1] = half_height; v.position[2] = 0.0f;
        v.normal[0] = 0.0f; v.normal[1] = 1.0f; v.normal[2] = 0.0f;
        v.uv[0] = 0.5f; v.uv[1] = 0.5f;
        v.tangent[0] = 1.0f; v.tangent[1] = 0.0f; v.tangent[2] = 0.0f; v.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v);
    }

    for (uint32_t i = 0; i <= segments; ++i) {
        float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;
        Mesh::Vertex v;
        v.position[0] = x; v.position[1] = half_height; v.position[2] = z;
        v.normal[0] = 0.0f; v.normal[1] = 1.0f; v.normal[2] = 0.0f;
        v.uv[0] = (x / radius) * 0.5f + 0.5f;
        v.uv[1] = (z / radius) * 0.5f + 0.5f;
        v.tangent[0] = 1.0f; v.tangent[1] = 0.0f; v.tangent[2] = 0.0f; v.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v);
    }

    uint32_t top_ring_start = top_center_idx + 1;
    for (uint32_t i = 0; i < segments; ++i) {
        mesh->indices_.push_back(top_center_idx);
        mesh->indices_.push_back(top_ring_start + i);
        mesh->indices_.push_back(top_ring_start + i + 1);
    }

    // Bottom cap
    uint32_t bottom_center_idx = static_cast<uint32_t>(mesh->vertices_.size());
    {
        Mesh::Vertex v;
        v.position[0] = 0.0f; v.position[1] = -half_height; v.position[2] = 0.0f;
        v.normal[0] = 0.0f; v.normal[1] = -1.0f; v.normal[2] = 0.0f;
        v.uv[0] = 0.5f; v.uv[1] = 0.5f;
        v.tangent[0] = 1.0f; v.tangent[1] = 0.0f; v.tangent[2] = 0.0f; v.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v);
    }

    for (uint32_t i = 0; i <= segments; ++i) {
        float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;
        Mesh::Vertex v;
        v.position[0] = x; v.position[1] = -half_height; v.position[2] = z;
        v.normal[0] = 0.0f; v.normal[1] = -1.0f; v.normal[2] = 0.0f;
        v.uv[0] = (x / radius) * 0.5f + 0.5f;
        v.uv[1] = (z / radius) * 0.5f + 0.5f;
        v.tangent[0] = 1.0f; v.tangent[1] = 0.0f; v.tangent[2] = 0.0f; v.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v);
    }

    uint32_t bottom_ring_start = bottom_center_idx + 1;
    for (uint32_t i = 0; i < segments; ++i) {
        mesh->indices_.push_back(bottom_center_idx);
        mesh->indices_.push_back(bottom_ring_start + i + 1);
        mesh->indices_.push_back(bottom_ring_start + i);
    }

    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateCone() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:cone";

    const uint32_t segments = 32;
    const float radius = 0.5f;
    const float half_height = 0.5f;

    Mesh::Vertex apex;
    apex.position[0] = 0.0f;
    apex.position[1] = half_height;
    apex.position[2] = 0.0f;
    apex.normal[0] = 0.0f;
    apex.normal[1] = 1.0f;
    apex.normal[2] = 0.0f;
    apex.uv[0] = 0.5f;
    apex.uv[1] = 1.0f;
    apex.tangent[0] = 1.0f; apex.tangent[1] = 0.0f; apex.tangent[2] = 0.0f; apex.tangent[3] = 1.0f;
    uint32_t apex_index = 0;
    mesh->vertices_.push_back(apex);

    for (uint32_t i = 0; i <= segments; ++i) {
        float angle = static_cast<float>(i) / segments * 2.0f * 3.14159265f;
        float x = std::cos(angle) * radius;
        float z = std::sin(angle) * radius;
        float u = static_cast<float>(i) / segments;

        float slant = radius / std::sqrt(radius * radius + half_height * half_height * 4.0f);
        float ny = half_height * 2.0f / std::sqrt(radius * radius + half_height * half_height * 4.0f);

        Mesh::Vertex v;
        v.position[0] = x;
        v.position[1] = -half_height;
        v.position[2] = z;
        v.normal[0] = x / radius * slant;
        v.normal[1] = ny;
        v.normal[2] = z / radius * slant;
        v.uv[0] = u;
        v.uv[1] = 0.0f;
        v.tangent[0] = -z / radius; v.tangent[1] = 0.0f; v.tangent[2] = x / radius; v.tangent[3] = 1.0f;
        mesh->vertices_.push_back(v);
    }

    for (uint32_t i = 0; i < segments; ++i) {
        uint32_t curr = apex_index + 1 + i;
        uint32_t next = apex_index + 1 + i + 1;
        mesh->indices_.push_back(apex_index);
        mesh->indices_.push_back(curr);
        mesh->indices_.push_back(next);
    }

    Mesh::Vertex center;
    center.position[0] = 0.0f;
    center.position[1] = -half_height;
    center.position[2] = 0.0f;
    center.normal[0] = 0.0f;
    center.normal[1] = -1.0f;
    center.normal[2] = 0.0f;
    center.uv[0] = 0.5f;
    center.uv[1] = 0.5f;
    center.tangent[0] = 1.0f; center.tangent[1] = 0.0f; center.tangent[2] = 0.0f; center.tangent[3] = 1.0f;
    uint32_t center_index = static_cast<uint32_t>(mesh->vertices_.size());
    mesh->vertices_.push_back(center);

    for (uint32_t i = 0; i < segments; ++i) {
        uint32_t curr = apex_index + 1 + i;
        uint32_t next = apex_index + 1 + i + 1;
        mesh->indices_.push_back(center_index);
        mesh->indices_.push_back(next);
        mesh->indices_.push_back(curr);
    }

    mesh->loaded_ = true;
    return mesh;
}

} // namespace leisure
