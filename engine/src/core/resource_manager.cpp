#include "leisure/core/resource_manager.h"
#include "leisure/rhi/rhi_factory.h"
#include "rhi/backend/vulkan/vulkan_rhi_texture.h"
#include "rhi/backend/vulkan/vulkan_rhi_shader.h"
#include "rhi/backend/vulkan/vulkan_rhi_pipeline.h"
#include "leisure/rhi/rhi_device.h"
#include <spdlog/spdlog.h>
#include <fstream>
#include <cmath>
#include <unordered_map>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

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

            // Create GPU texture
            RHITextureFormat format = RHITextureFormat::R8G8B8A8_SRGB;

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
            texture = LoadTexture(tex_path);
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

        auto& pbr = material->pbr_info_;

        // PBR Metallic-Roughness
        if (gltf_mat.values.find("baseColorFactor") != gltf_mat.values.end()) {
            const auto& v = gltf_mat.values.at("baseColorFactor");
            pbr.base_color = glm::vec4(
                static_cast<float>(v.ColorFactor()[0]),
                static_cast<float>(v.ColorFactor()[1]),
                static_cast<float>(v.ColorFactor()[2]),
                static_cast<float>(v.ColorFactor()[3]));
        }

        if (gltf_mat.values.find("metallicFactor") != gltf_mat.values.end()) {
            pbr.metallic = static_cast<float>(gltf_mat.values.at("metallicFactor").Factor());
        }

        if (gltf_mat.values.find("roughnessFactor") != gltf_mat.values.end()) {
            pbr.roughness = static_cast<float>(gltf_mat.values.at("roughnessFactor").Factor());
        }

        // Base color texture
        if (gltf_mat.values.find("baseColorTexture") != gltf_mat.values.end()) {
            int tex_idx = gltf_mat.values.at("baseColorTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    pbr.albedo_texture = model->textures_[our_idx]->GetPath();
                }
            }
        }

        // Metallic-roughness texture
        if (gltf_mat.values.find("metallicRoughnessTexture") != gltf_mat.values.end()) {
            int tex_idx = gltf_mat.values.at("metallicRoughnessTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    pbr.metallic_roughness_texture = model->textures_[our_idx]->GetPath();
                }
            }
        }

        // Normal texture
        if (gltf_mat.additionalValues.find("normalTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("normalTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    pbr.normal_texture = model->textures_[our_idx]->GetPath();
                }
            }
        }

        // Occlusion texture
        if (gltf_mat.additionalValues.find("occlusionTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("occlusionTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    pbr.occlusion_texture = model->textures_[our_idx]->GetPath();
                }
            }
        }

        // Emissive texture
        if (gltf_mat.additionalValues.find("emissiveTexture") != gltf_mat.additionalValues.end()) {
            int tex_idx = gltf_mat.additionalValues.at("emissiveTexture").TextureIndex();
            if (tex_idx >= 0 && tex_idx < static_cast<int>(gltf_tex_to_our_tex.size())) {
                int our_idx = gltf_tex_to_our_tex[tex_idx];
                if (our_idx >= 0 && our_idx < static_cast<int>(model->textures_.size())) {
                    pbr.emissive_texture = model->textures_[our_idx]->GetPath();
                }
            }
        }

        // Emissive factor
        if (gltf_mat.additionalValues.find("emissiveFactor") != gltf_mat.additionalValues.end()) {
            const auto& v = gltf_mat.additionalValues.at("emissiveFactor");
            pbr.emissive_factor = glm::vec3(
                static_cast<float>(v.ColorFactor()[0]),
                static_cast<float>(v.ColorFactor()[1]),
                static_cast<float>(v.ColorFactor()[2]));
        }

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

            // Get accessors
            const float* pos_data = nullptr;
            const float* normal_data = nullptr;
            const float* uv_data = nullptr;
            const float* tangent_data = nullptr;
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
                pos_data = reinterpret_cast<const float*>(buf.data.data() + bv.byteOffset + acc.byteOffset);
                vertex_count = static_cast<uint32_t>(acc.count);
            }

            // Normal (optional)
            {
                auto it = prim.attributes.find("NORMAL");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    normal_data = reinterpret_cast<const float*>(buf.data.data() + bv.byteOffset + acc.byteOffset);
                }
            }

            // Texcoord (optional)
            {
                auto it = prim.attributes.find("TEXCOORD_0");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    uv_data = reinterpret_cast<const float*>(buf.data.data() + bv.byteOffset + acc.byteOffset);
                }
            }

            // Tangent (optional)
            {
                auto it = prim.attributes.find("TANGENT");
                if (it != prim.attributes.end()) {
                    const auto& acc = gltf.accessors[it->second];
                    const auto& bv = gltf.bufferViews[acc.bufferView];
                    const auto& buf = gltf.buffers[bv.buffer];
                    tangent_data = reinterpret_cast<const float*>(buf.data.data() + bv.byteOffset + acc.byteOffset);
                }
            }

            // Build vertices
            uint32_t base_vertex = static_cast<uint32_t>(mesh->vertices_.size());
            for (uint32_t v = 0; v < vertex_count; ++v) {
                Mesh::Vertex vertex{};

                // Position
                if (pos_data) {
                    vertex.position[0] = pos_data[v * 3 + 0];
                    vertex.position[1] = pos_data[v * 3 + 1];
                    vertex.position[2] = pos_data[v * 3 + 2];
                }

                // Normal
                if (normal_data) {
                    vertex.normal[0] = normal_data[v * 3 + 0];
                    vertex.normal[1] = normal_data[v * 3 + 1];
                    vertex.normal[2] = normal_data[v * 3 + 2];
                } else {
                    vertex.normal[0] = 0.0f;
                    vertex.normal[1] = 1.0f;
                    vertex.normal[2] = 0.0f;
                }

                // Texcoord
                if (uv_data) {
                    vertex.uv[0] = uv_data[v * 2 + 0];
                    vertex.uv[1] = uv_data[v * 2 + 1];
                }

                // Tangent
                if (tangent_data) {
                    vertex.tangent[0] = tangent_data[v * 4 + 0];
                    vertex.tangent[1] = tangent_data[v * 4 + 1];
                    vertex.tangent[2] = tangent_data[v * 4 + 2];
                    vertex.tangent[3] = tangent_data[v * 4 + 3];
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

                if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                    const uint16_t* idx_data = reinterpret_cast<const uint16_t*>(
                        idx_buf.data.data() + idx_bv.byteOffset + idx_acc.byteOffset);
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        mesh->indices_.push_back(static_cast<uint32_t>(idx_data[i]) + base_vertex);
                    }
                } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
                    const uint32_t* idx_data = reinterpret_cast<const uint32_t*>(
                        idx_buf.data.data() + idx_bv.byteOffset + idx_acc.byteOffset);
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        mesh->indices_.push_back(idx_data[i] + base_vertex);
                    }
                } else if (idx_acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                    const uint8_t* idx_data = reinterpret_cast<const uint8_t*>(
                        idx_buf.data.data() + idx_bv.byteOffset + idx_acc.byteOffset);
                    for (uint32_t i = 0; i < idx_count; ++i) {
                        mesh->indices_.push_back(static_cast<uint32_t>(idx_data[i]) + base_vertex);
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

    model->loaded_ = true;
    gltf_models_[path] = model;
    SPDLOG_INFO("glTF model loaded: {} ({} meshes, {} materials, {} textures)",
               path, model->meshes_.size(), model->materials_.size(), model->textures_.size());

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
    SPDLOG_INFO("Resource cache cleared");
}

// ========== IBL Environment Map Loading ==========

// Spherical coordinates for equirectangular sampling
static glm::vec3 DirectionFromEquirect(float u, float v) {
    float phi = v * glm::pi<float>();
    float theta = u * 2.0f * glm::pi<float>();
    return glm::vec3(
        std::sin(phi) * std::cos(theta),
        std::cos(phi),
        std::sin(phi) * std::sin(theta)
    );
}

// Convert equirectangular HDR to cube map face
// Vulkan-standard cube map face basis vectors
// For each face: face_dir = normal pointing out from cube center
// right = +sc direction (image +x), up = +tc direction (image +y, which is -Y in Vulkan)
// sc/tc from Vulkan Spec 16.5.3: UV = ((sc/|ma|)+1)/2, ((tc/|ma|)+1)/2
static void EquirectToFace(const float* hdr_data, int hdr_w, int hdr_h,
                           float* face_data, int face_size, int face_index) {
    // Face directions: +X, -X, +Y, -Y, +Z, -Z
    // sc = right direction, tc = up direction (Vulkan convention)
    glm::vec3 face_dirs[6] = {
        { 1,  0,  0}, {-1,  0,  0}, { 0,  1,  0},
        { 0, -1,  0}, { 0,  0,  1}, { 0,  0, -1},
    };
    // right = +sc direction in world space
    glm::vec3 right_dirs[6] = {
        { 0,  0, -1}, { 0,  0,  1}, { 1,  0,  0},   // +X: sc=-z, -X: sc=+z, +Y: sc=+x
        { 1,  0,  0}, { 1,  0,  0}, {-1,  0,  0},   // -Y: sc=+x, +Z: sc=+x, -Z: sc=-x
    };
    // up = +tc direction in world space (tc goes down in Vulkan image coords)
    glm::vec3 up_dirs[6] = {
        { 0, -1,  0}, { 0, -1,  0}, { 0,  0, -1},   // +X: tc=-y, -X: tc=-y, +Y: tc=-z
        { 0,  0,  1}, { 0, -1,  0}, { 0, -1,  0},   // -Y: tc=+z, +Z: tc=-y, -Z: tc=-y
    };

    glm::vec3 face_dir = face_dirs[face_index];
    glm::vec3 right = right_dirs[face_index];
    glm::vec3 up = up_dirs[face_index];

    for (int y = 0; y < face_size; ++y) {
        for (int x = 0; x < face_size; ++x) {
            // u, v in [-1, 1], mapping image (x,y) to (sc, tc) space
            float u = (static_cast<float>(x) / (face_size - 1) - 0.5f) * 2.0f;  // sc
            float v = (static_cast<float>(y) / (face_size - 1) - 0.5f) * 2.0f;  // tc
            glm::vec3 dir = glm::normalize(face_dir + right * u + up * v);

            // Convert to equirectangular coordinates
            float phi = std::acos(dir.y);
            float theta = std::atan2(dir.z, dir.x);

            float eq_u = theta / (2.0f * glm::pi<float>()) + 0.5f;
            float eq_v = phi / glm::pi<float>();

            int px = static_cast<int>(eq_u * (hdr_w - 1));
            int py = static_cast<int>(eq_v * (hdr_h - 1));
            px = std::max(0, std::min(px, hdr_w - 1));
            py = std::max(0, std::min(py, hdr_h - 1));

            size_t idx = (static_cast<size_t>(py) * hdr_w + px) * 4;
            size_t out_idx = (static_cast<size_t>(y) * face_size + x) * 4;

            face_data[out_idx + 0] = hdr_data[idx + 0];
            face_data[out_idx + 1] = hdr_data[idx + 1];
            face_data[out_idx + 2] = hdr_data[idx + 2];
            face_data[out_idx + 3] = 1.0f;
        }
    }
}

// Compute irradiance by convolving the environment cube map (Lambertian BRDF)
static void ComputeIrradiance(const float* env_faces[6], int env_face_size,
                              float* out_faces[6], int out_face_size) {
    // Vulkan-standard cube map face basis (same as EquirectToFace)
    glm::vec3 face_dirs[6] = {
        { 1,  0,  0}, {-1,  0,  0}, { 0,  1,  0},
        { 0, -1,  0}, { 0,  0,  1}, { 0,  0, -1},
    };
    glm::vec3 right_dirs[6] = {
        { 0,  0, -1}, { 0,  0,  1}, { 1,  0,  0},
        { 1,  0,  0}, { 1,  0,  0}, {-1,  0,  0},
    };
    glm::vec3 up_dirs[6] = {
        { 0, -1,  0}, { 0, -1,  0}, { 0,  0, -1},
        { 0,  0,  1}, { 0, -1,  0}, { 0, -1,  0},
    };

    const int num_samples = 512;

    for (int face = 0; face < 6; ++face) {
        glm::vec3 face_dir = face_dirs[face];
        glm::vec3 right = right_dirs[face];
        glm::vec3 up = up_dirs[face];

        for (int y = 0; y < out_face_size; ++y) {
            for (int x = 0; x < out_face_size; ++x) {
                float u = (static_cast<float>(x) / (out_face_size - 1) - 0.5f) * 2.0f;
                float v = (static_cast<float>(y) / (out_face_size - 1) - 0.5f) * 2.0f;
                glm::vec3 N = glm::normalize(face_dir + right * u + up * v);

                // Tangent space basis around N
                glm::vec3 up_vec = std::abs(N.y) < 0.999f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
                glm::vec3 T = glm::normalize(glm::cross(up_vec, N));
                glm::vec3 B = glm::cross(N, T);

                glm::vec3 irradiance(0.0f);
                float total_weight = 0.0f;

                for (int si = 0; si < num_samples; ++si) {
                    float phi = 2.0f * glm::pi<float>() * static_cast<float>(si) / num_samples;
                    float cos_theta = static_cast<float>(si + 1) / num_samples;
                    float sin_theta = std::sqrt(1.0f - cos_theta * cos_theta);

                    // Hemisphere sample in world space
                    glm::vec3 sample_dir = T * (std::cos(phi) * sin_theta) +
                                          B * (std::sin(phi) * sin_theta) +
                                          N * cos_theta;

                    // Sample the environment cube map (Vulkan standard coordinates)
                    float ax = std::abs(sample_dir.x), ay = std::abs(sample_dir.y), az = std::abs(sample_dir.z);
                    float sc, tc, ma;
                    int env_face_idx;

                    if (ax >= ay && ax >= az) {
                        env_face_idx = (sample_dir.x > 0) ? 0 : 1;
                        sc = (sample_dir.x > 0) ? -sample_dir.z : sample_dir.z;
                        tc = -sample_dir.y;
                        ma = ax;
                    } else if (ay >= ax && ay >= az) {
                        env_face_idx = (sample_dir.y > 0) ? 2 : 3;
                        sc = sample_dir.x;
                        tc = (sample_dir.y > 0) ? -sample_dir.z : sample_dir.z;
                        ma = ay;
                    } else {
                        env_face_idx = (sample_dir.z > 0) ? 4 : 5;
                        sc = (sample_dir.z > 0) ? sample_dir.x : -sample_dir.x;
                        tc = -sample_dir.y;
                        ma = az;
                    }

                    float env_face_u = (sc / ma + 1.0f) * 0.5f;
                    float env_face_v = (tc / ma + 1.0f) * 0.5f;

                    int px = static_cast<int>(env_face_u * (env_face_size - 1));
                    int py = static_cast<int>(env_face_v * (env_face_size - 1));
                    px = std::max(0, std::min(px, env_face_size - 1));
                    py = std::max(0, std::min(py, env_face_size - 1));

                    size_t idx = (static_cast<size_t>(py) * env_face_size + px) * 4;
                    const float* env = env_faces[env_face_idx];

                    float weight = cos_theta;  // Lambertian weight
                    irradiance += glm::vec3(env[idx], env[idx + 1], env[idx + 2]) * weight;
                    total_weight += weight;
                }

                irradiance /= total_weight;

                size_t out_idx = (static_cast<size_t>(y) * out_face_size + x) * 4;
                out_faces[face][out_idx + 0] = irradiance.x;
                out_faces[face][out_idx + 1] = irradiance.y;
                out_faces[face][out_idx + 2] = irradiance.z;
                out_faces[face][out_idx + 3] = 1.0f;
            }
        }
    }
}

// Helper: sample environment cube map by direction
// Uses Vulkan-standard cube map coordinate convention (matches GPU textureCube sampling)
static glm::vec3 SampleEnvCube(const float* env_faces[6], int env_face_size, const glm::vec3& L) {
    float ax = std::abs(L.x), ay = std::abs(L.y), az = std::abs(L.z);
    float sc, tc, ma;
    int env_face_idx;

    if (ax >= ay && ax >= az) {
        env_face_idx = (L.x > 0) ? 0 : 1;
        sc = (L.x > 0) ? -L.z : L.z;
        tc = -L.y;
        ma = ax;
    } else if (ay >= ax && ay >= az) {
        env_face_idx = (L.y > 0) ? 2 : 3;
        sc = L.x;
        tc = (L.y > 0) ? -L.z : L.z;
        ma = ay;
    } else {
        env_face_idx = (L.z > 0) ? 4 : 5;
        sc = (L.z > 0) ? L.x : -L.x;
        tc = -L.y;
        ma = az;
    }

    float env_u = (sc / ma + 1.0f) * 0.5f;
    float env_v = (tc / ma + 1.0f) * 0.5f;
    int px = static_cast<int>(env_u * (env_face_size - 1));
    int py = static_cast<int>(env_v * (env_face_size - 1));
    px = std::max(0, std::min(px, env_face_size - 1));
    py = std::max(0, std::min(py, env_face_size - 1));

    size_t idx = (static_cast<size_t>(py) * env_face_size + px) * 4;
    const float* env = env_faces[env_face_idx];
    return glm::vec3(env[idx], env[idx + 1], env[idx + 2]);
}

// Compute prefiltered environment map for specular IBL
static void ComputePrefilteredFace(const float* env_faces[6], int env_face_size,
                                   float* out_face, int out_face_size, int face_index, float roughness) {
    // Vulkan-standard cube map face basis (same as EquirectToFace)
    glm::vec3 face_dirs[6] = {
        { 1,  0,  0}, {-1,  0,  0}, { 0,  1,  0},
        { 0, -1,  0}, { 0,  0,  1}, { 0,  0, -1},
    };
    glm::vec3 right_dirs[6] = {
        { 0,  0, -1}, { 0,  0,  1}, { 1,  0,  0},
        { 1,  0,  0}, { 1,  0,  0}, {-1,  0,  0},
    };
    glm::vec3 up_dirs[6] = {
        { 0, -1,  0}, { 0, -1,  0}, { 0,  0, -1},
        { 0,  0,  1}, { 0, -1,  0}, { 0, -1,  0},
    };

    glm::vec3 face_dir = face_dirs[face_index];
    glm::vec3 right = right_dirs[face_index];
    glm::vec3 up = up_dirs[face_index];

    // More samples for smaller faces (where computation is cheap), fewer for large faces
    const int num_samples = (out_face_size >= 256) ? 128 : ((out_face_size >= 128) ? 256 : 512);

    for (int y = 0; y < out_face_size; ++y) {
        for (int x = 0; x < out_face_size; ++x) {
            float u = (static_cast<float>(x) / (out_face_size - 1) - 0.5f) * 2.0f;
            float v = (static_cast<float>(y) / (out_face_size - 1) - 0.5f) * 2.0f;
            glm::vec3 R = glm::normalize(face_dir + right * u + up * v);

            glm::vec3 prefiltered(0.0f);
            float total_weight = 0.0f;

            if (roughness < 0.01f) {
                // For near-zero roughness, just sample the reflection direction
                prefiltered = SampleEnvCube(env_faces, env_face_size, R);
                total_weight = 1.0f;
            } else {
                // Tangent space
                glm::vec3 up_vec = std::abs(R.y) < 0.999f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
                glm::vec3 T = glm::normalize(glm::cross(up_vec, R));
                glm::vec3 B = glm::cross(R, T);

                for (int si = 0; si < num_samples; ++si) {
                    float xi1 = static_cast<float>(si + 1) / num_samples;
                    float xi2 = static_cast<float>((si * 7919 + 104729) % num_samples) / num_samples;

                    float phi = 2.0f * glm::pi<float>() * xi2;
                    float cos_theta = std::sqrt((1.0f - xi1) / (1.0f + (roughness * roughness - 1.0f) * xi1));
                    float sin_theta = std::sqrt(1.0f - cos_theta * cos_theta);

                    glm::vec3 H = T * (std::cos(phi) * sin_theta) +
                                 B * (std::sin(phi) * sin_theta) +
                                 R * cos_theta;
                    glm::vec3 L = glm::normalize(2.0f * glm::dot(R, H) * H - R);

                    float NdotL = glm::dot(R, L);
                    if (NdotL > 0.0f) {
                        prefiltered += SampleEnvCube(env_faces, env_face_size, L) * NdotL;
                        total_weight += NdotL;
                    }
                }
            }

            if (total_weight > 0.0f) prefiltered /= total_weight;

            size_t out_idx = (static_cast<size_t>(y) * out_face_size + x) * 4;
            out_face[out_idx + 0] = prefiltered.x;
            out_face[out_idx + 1] = prefiltered.y;
            out_face[out_idx + 2] = prefiltered.z;
            out_face[out_idx + 3] = 1.0f;
        }
    }
}

// Helper: GGX Geometry for BRDF LUT computation (same as shader)
static float GeometrySchlickGGX_CPU(float NdotV, float roughness) {
    float r = roughness + 1.0f;
    float k = (r * r) / 8.0f;
    float nom = NdotV;
    float denom = NdotV * (1.0f - k) + k;
    return nom / denom;
}

static float GeometrySmith_CPU(const glm::vec3& N, const glm::vec3& V, const glm::vec3& L, float roughness) {
    float NdotV = std::max(glm::dot(N, V), 0.0f);
    float NdotL = std::max(glm::dot(N, L), 0.0f);
    return GeometrySchlickGGX_CPU(NdotV, roughness) * GeometrySchlickGGX_CPU(NdotL, roughness);
}

// Generate BRDF LUT texture (RG16F)
static void GenerateBRDFLUT(float* lut_data, int lut_size) {
    for (int y = 0; y < lut_size; ++y) {
        float roughness = static_cast<float>(y) / (lut_size - 1);
        roughness = std::max(roughness, 0.04f);

        for (int x = 0; x < lut_size; ++x) {
            float n_dot_v = static_cast<float>(x + 1) / lut_size;

            glm::vec3 V(std::sqrt(1.0f - n_dot_v * n_dot_v), 0.0f, n_dot_v);

            float A = 0.0f;  // scale
            float B = 0.0f;  // bias

            const int num_samples = 128;
            for (int si = 0; si < num_samples; ++si) {
                float xi1 = static_cast<float>(si + 1) / num_samples;
                float xi2 = static_cast<float>((si * 7919 + 104729) % num_samples) / num_samples;

                float phi = 2.0f * glm::pi<float>() * xi2;
                float cos_theta = std::sqrt((1.0f - xi1) / (1.0f + (roughness * roughness - 1.0f) * xi1));
                float sin_theta = std::sqrt(1.0f - cos_theta * cos_theta);

                glm::vec3 H(std::cos(phi) * sin_theta, std::sin(phi) * sin_theta, cos_theta);
                glm::vec3 L = 2.0f * glm::dot(V, H) * H - V;

                float NdotL = std::max(L.z, 0.0f);
                float NdotH = std::max(H.z, 0.0f);
                float VdotH = std::max(glm::dot(V, H), 0.0f);

                if (NdotL > 0.0f) {
                    // GGX Geometry
                    float G = GeometrySmith_CPU(glm::vec3(0, 0, 1), V, L, roughness);

                    float G_vis = (G * VdotH) / (NdotH * n_dot_v + 0.0001f);
                    float Fc = std::pow(1.0f - VdotH, 5.0f);

                    A += (1.0f - Fc) * G_vis;
                    B += Fc * G_vis;
                }
            }

            A /= num_samples;
            B /= num_samples;

            size_t idx = (static_cast<size_t>(y) * lut_size + x) * 2;
            lut_data[idx + 0] = A;
            lut_data[idx + 1] = B;
        }
    }
}

bool ResourceManager::LoadEnvironmentMap(const std::string& path, uint32_t cube_face_size,
                                         std::shared_ptr<Texture>& out_irradiance,
                                         std::shared_ptr<Texture>& out_prefiltered,
                                         std::shared_ptr<Texture>& out_brdf_lut) {
    SPDLOG_INFO("Loading HDR environment map: {} (cube face size={})", path, cube_face_size);

    // Load HDR using stb_image
    int hdr_width, hdr_height, hdr_channels;
    float* hdr_data = stbi_loadf(path.c_str(), &hdr_width, &hdr_height, &hdr_channels, 4);
    if (!hdr_data) {
        SPDLOG_ERROR("Failed to load HDR: {} - {}", path, stbi_failure_reason());
        return false;
    }
    SPDLOG_INFO("HDR loaded: {}x{}, {} channels", hdr_width, hdr_height, hdr_channels);

    // Step 1: Convert equirectangular to cube map faces
    float* env_faces[6];
    for (int i = 0; i < 6; ++i) {
        env_faces[i] = new float[cube_face_size * cube_face_size * 4];
    }

    for (int i = 0; i < 6; ++i) {
        EquirectToFace(hdr_data, hdr_width, hdr_height, env_faces[i], cube_face_size, i);
    }

    // Step 2: Compute irradiance map (smaller size)
    uint32_t irradiance_size = 32;
    float* irradiance_faces[6];
    for (int i = 0; i < 6; ++i) {
        irradiance_faces[i] = new float[irradiance_size * irradiance_size * 4];
    }
    ComputeIrradiance(const_cast<const float**>(env_faces), cube_face_size, irradiance_faces, irradiance_size);

    // Upload irradiance cube map
    {
        CubeMapFaceData face_data[6];
        for (int i = 0; i < 6; ++i) {
            face_data[i].data = irradiance_faces[i];
            face_data[i].width = irradiance_size;
            face_data[i].height = irradiance_size;
        }

        auto irradiance_texture = std::make_shared<Texture>();
        irradiance_texture->path_ = path + "::irradiance";
        irradiance_texture->info_.width = irradiance_size;
        irradiance_texture->info_.height = irradiance_size;
        irradiance_texture->info_.channels = 4;

        irradiance_texture->rhi_texture_ = CreateRHICubeMap(
            device_, irradiance_size,
            RHITextureFormat::R32G32B32A32_SFLOAT,
            RHITextureUsage::Sampled,
            1, face_data);

        RHISamplerDesc sampler_desc;
        sampler_desc.min_filter = RHISamplerFilter::Linear;
        sampler_desc.mag_filter = RHISamplerFilter::Linear;
        sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.max_lod = 1.0f;
        irradiance_texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
        irradiance_texture->loaded_ = true;

        out_irradiance = irradiance_texture;
    }

    // Step 3: Compute prefiltered environment map (multiple mip levels)
    uint32_t prefilter_mip_levels = 5;
    {
        // For each mip level, compute face data
        // We create a single cube map and upload each mip level separately
        uint32_t base_size = cube_face_size;

        // Allocate face data for all mip levels
        std::vector<std::vector<std::vector<float>>> mip_face_data(prefilter_mip_levels);
        for (uint32_t mip = 0; mip < prefilter_mip_levels; ++mip) {
            uint32_t mip_size = std::max(1u, base_size >> mip);
            mip_face_data[mip].resize(6);
            for (int f = 0; f < 6; ++f) {
                mip_face_data[mip][f].resize(mip_size * mip_size * 4);
            }
        }

        // Compute each mip level
        for (uint32_t mip = 0; mip < prefilter_mip_levels; ++mip) {
            float roughness = (mip == 0) ? 0.0f : static_cast<float>(mip) / (prefilter_mip_levels - 1);
            uint32_t mip_size = std::max(1u, base_size >> mip);

            SPDLOG_DEBUG("Computing prefiltered mip {} ({}x{}, roughness={:.3f})",
                        mip, mip_size, mip_size, roughness);

            for (int f = 0; f < 6; ++f) {
                ComputePrefilteredFace(const_cast<const float**>(env_faces), cube_face_size,
                                      mip_face_data[mip][f].data(), mip_size, f, roughness);
            }
        }

        // Upload all mip levels
        CubeMapFaceData mip0_face_data[6];
        for (int i = 0; i < 6; ++i) {
            mip0_face_data[i].data = mip_face_data[0][i].data();
            mip0_face_data[i].width = base_size;
            mip0_face_data[i].height = base_size;
        }

        auto prefiltered_texture = std::make_shared<Texture>();
        prefiltered_texture->path_ = path + "::prefiltered";
        prefiltered_texture->info_.width = base_size;
        prefiltered_texture->info_.height = base_size;
        prefiltered_texture->info_.channels = 4;

        prefiltered_texture->rhi_texture_ = CreateRHICubeMap(
            device_, base_size,
            RHITextureFormat::R32G32B32A32_SFLOAT,
            RHITextureUsage::Sampled | RHITextureUsage::TransferDst,
            prefilter_mip_levels, mip0_face_data);

        // Upload additional mip levels manually via staging buffer
        // We'll use a simple approach: create a temporary Vulkan command buffer for each mip
        if (auto* vk_tex = dynamic_cast<VulkanRHITexture*>(prefiltered_texture->rhi_texture_.get())) {
            // Upload mip levels 1..N using vkCmdCopyBufferToImage
            VkDevice logical_device = static_cast<VkDevice>(device_->GetNativeDevice());
            VmaAllocator allocator = static_cast<VmaAllocator>(device_->GetVmaAllocator());
            VkQueue queue = static_cast<VkQueue>(device_->GetNativeGraphicsQueue());
            VkCommandPool cmd_pool = static_cast<VkCommandPool>(device_->GetNativeCommandPool());

            VkImage image = static_cast<VkImage>(vk_tex->GetNativeImage());

            for (uint32_t mip = 1; mip < prefilter_mip_levels; ++mip) {
                uint32_t mip_size = std::max(1u, base_size >> mip);
                size_t mip_face_bytes = static_cast<size_t>(mip_size) * mip_size * 4 * sizeof(float);
                size_t total_mip_bytes = mip_face_bytes * 6;

                // Create staging buffer
                VkBuffer staging_buffer;
                VmaAllocation staging_alloc;
                VkBufferCreateInfo buf_info{};
                buf_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
                buf_info.size = total_mip_bytes;
                buf_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
                VmaAllocationCreateInfo alloc_info{};
                alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
                alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
                vmaCreateBuffer(allocator, &buf_info, &alloc_info, &staging_buffer, &staging_alloc, nullptr);

                void* mapped;
                vmaMapMemory(allocator, staging_alloc, &mapped);
                uint8_t* dst = static_cast<uint8_t*>(mapped);
                for (int f = 0; f < 6; ++f) {
                    memcpy(dst + f * mip_face_bytes, mip_face_data[mip][f].data(), mip_face_bytes);
                }
                vmaUnmapMemory(allocator, staging_alloc);

                // Command buffer
                VkCommandBuffer cmd;
                VkCommandBufferAllocateInfo cmd_info{};
                cmd_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
                cmd_info.commandPool = cmd_pool;
                cmd_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                cmd_info.commandBufferCount = 1;
                vkAllocateCommandBuffers(logical_device, &cmd_info, &cmd);

                VkCommandBufferBeginInfo begin{};
                begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                vkBeginCommandBuffer(cmd, &begin);

                // Transition mip level to TRANSFER_DST
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                barrier.subresourceRange.baseMipLevel = mip;
                barrier.subresourceRange.levelCount = 1;
                barrier.subresourceRange.baseArrayLayer = 0;
                barrier.subresourceRange.layerCount = 6;
                barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                                    0, nullptr, 0, nullptr, 1, &barrier);

                // Copy each face
                VkBufferImageCopy regions[6];
                for (int f = 0; f < 6; ++f) {
                    regions[f] = {};
                    regions[f].bufferOffset = f * mip_face_bytes;
                    regions[f].imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                    regions[f].imageSubresource.mipLevel = mip;
                    regions[f].imageSubresource.baseArrayLayer = static_cast<uint32_t>(f);
                    regions[f].imageSubresource.layerCount = 1;
                    regions[f].imageExtent = {mip_size, mip_size, 1};
                }
                vkCmdCopyBufferToImage(cmd, staging_buffer, image,
                                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 6, regions);

                // Transition back to SHADER_READ_ONLY
                barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                                    0, nullptr, 0, nullptr, 1, &barrier);

                vkEndCommandBuffer(cmd);

                VkSubmitInfo submit{};
                submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
                vkQueueWaitIdle(queue);

                vkFreeCommandBuffers(logical_device, cmd_pool, 1, &cmd);
                vmaDestroyBuffer(allocator, staging_buffer, staging_alloc);
            }
        }

        RHISamplerDesc sampler_desc;
        sampler_desc.min_filter = RHISamplerFilter::Linear;
        sampler_desc.mag_filter = RHISamplerFilter::Linear;
        sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.max_lod = static_cast<float>(prefilter_mip_levels - 1);
        prefiltered_texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
        prefiltered_texture->loaded_ = true;

        out_prefiltered = prefiltered_texture;
    }

    // Step 4: Generate BRDF LUT
    {
        int lut_size = 256;
        float* lut_data = new float[lut_size * lut_size * 2];  // RG16F
        GenerateBRDFLUT(lut_data, lut_size);

        auto lut_texture = std::make_shared<Texture>();
        lut_texture->path_ = path + "::brdf_lut";
        lut_texture->info_.width = lut_size;
        lut_texture->info_.height = lut_size;
        lut_texture->info_.channels = 2;

        lut_texture->rhi_texture_ = CreateRHITexture(
            device_, lut_size, lut_size,
            RHITextureFormat::R16G16_SFLOAT,
            RHITextureUsage::Sampled,
            lut_data);

        delete[] lut_data;

        RHISamplerDesc sampler_desc;
        sampler_desc.min_filter = RHISamplerFilter::Linear;
        sampler_desc.mag_filter = RHISamplerFilter::Linear;
        sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
        sampler_desc.max_lod = 1.0f;
        lut_texture->rhi_sampler_ = CreateRHISampler(device_, sampler_desc);
        lut_texture->loaded_ = true;

        out_brdf_lut = lut_texture;
    }

    // Cleanup
    stbi_image_free(hdr_data);
    for (int i = 0; i < 6; ++i) {
        delete[] env_faces[i];
        delete[] irradiance_faces[i];
    }

    SPDLOG_INFO("Environment map loaded and IBL textures generated successfully");
    return true;
}

// Private implementation methods

std::shared_ptr<Texture> ResourceManager::LoadTextureFromFile(const std::string& path) {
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
        RHITextureFormat::R8G8B8A8_SRGB,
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
