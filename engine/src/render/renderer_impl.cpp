#include "leisure/render/renderer_impl.h"
#include "leisure/core/performance_stats.h"
#include "leisure/render/post_processing.h"
#include "leisure/render/render_graph.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <glm/glm.hpp>
#include <sstream>
#include <unordered_set>

#include <slang/slang-com-ptr.h>
#include <slang/slang.h>

namespace leisure {
    namespace {
        uint32_t ShaderPropertyTypeSize(ShaderPropertyType type) {
            switch (type) {
                case ShaderPropertyType::Float:
                case ShaderPropertyType::Int:
                    return 4;
                case ShaderPropertyType::Vector2:
                    return 8;
                case ShaderPropertyType::Vector3:
                    return 12;
                case ShaderPropertyType::Vector4:
                    return 16;
                case ShaderPropertyType::Matrix4:
                    return 64;
                default:
                    return 0;
            }
        }

        void CopyBytes(std::vector<uint8_t>& data, uint32_t offset, uint32_t size, const void* source) {
            if (offset + size > data.size() || !source) return;
            std::memcpy(data.data() + offset, source, size);
        }

        const ShaderProperty* FindProperty(const ShaderLayout& layout, const std::string& name) {
            for (const auto& property : layout.push_constant_properties) {
                if (property.name == name) return &property;
            }
            return nullptr;
        }

        uint32_t StageFlagsForRHIShaderStage(RHIShaderStage stage) {
            switch (stage) {
                case RHIShaderStage::Vertex:
                    return ShaderStage::Vertex;
                case RHIShaderStage::Fragment:
                    return ShaderStage::Fragment;
                case RHIShaderStage::Compute:
                    return ShaderStage::Compute;
                default:
                    return 0;
            }
        }

        RHIDepthCompareOp ToRHIDepthCompareOp(DepthCompareOp op) {
            return static_cast<RHIDepthCompareOp>(static_cast<uint32_t>(op));
        }

        RHIBlendFactor ToRHIBlendFactor(BlendFactor factor) {
            return static_cast<RHIBlendFactor>(static_cast<uint32_t>(factor));
        }

        RHIBlendOp ToRHIBlendOp(BlendOp op) {
            return static_cast<RHIBlendOp>(static_cast<uint32_t>(op));
        }

        uint32_t ToRenderFormat(RHITextureFormat format) {
            switch (format) {
                case RHITextureFormat::R8G8B8A8_UNORM:
                    return Format::R8G8B8A8_UNORM;
                case RHITextureFormat::R8G8B8A8_SRGB:
                    return Format::R8G8B8A8_SRGB;
                case RHITextureFormat::B8G8R8A8_UNORM:
                    return Format::B8G8R8A8_UNORM;
                case RHITextureFormat::B8G8R8A8_SRGB:
                    return Format::B8G8R8A8_SRGB;
                case RHITextureFormat::R16G16B16A16_SFLOAT:
                    return Format::R16G16B16A16_SFLOAT;
                case RHITextureFormat::D32_SFLOAT:
                    return Format::D32_SFLOAT;
                default:
                    return Format::R8G8B8A8_UNORM;
            }
        }

        std::string BuildPipelineCacheKey(const GraphicsPipelineDesc& desc) {
            std::ostringstream key;
            key << desc.vertex_shader << '|'
                << desc.fragment_shader << '|'
                << desc.topology << '|'
                << desc.polygon_mode << '|'
                << desc.cull_mode << '|'
                << desc.front_face << '|'
                << desc.color_write_mask << '|'
                << desc.dynamic_states << '|'
                << desc.color_attachment_format << '|'
                << desc.color_attachment_count << '|'
                << desc.depth_attachment_format << '|'
                << desc.depth_test_enable << '|'
                << desc.depth_write_enable << '|'
                << static_cast<uint32_t>(desc.depth_compare_op) << '|'
                << desc.blend_enable << '|'
                << static_cast<uint32_t>(desc.source_color_blend_factor) << '|'
                << static_cast<uint32_t>(desc.destination_color_blend_factor) << '|'
                << static_cast<uint32_t>(desc.color_blend_op) << '|'
                << static_cast<uint32_t>(desc.source_alpha_blend_factor) << '|'
                << static_cast<uint32_t>(desc.destination_alpha_blend_factor) << '|'
                << static_cast<uint32_t>(desc.alpha_blend_op);
            return key.str();
        }

        std::string BlobText(slang::IBlob* blob) {
            if (!blob || !blob->getBufferPointer()) {
                return {};
            }
            return std::string(
                static_cast<const char*>(blob->getBufferPointer()),
                blob->getBufferSize());
        }

        ShaderPropertyType ToShaderPropertyType(slang::TypeReflection* type) {
            if (!type) {
                return ShaderPropertyType::Unknown;
            }
            switch (type->getKind()) {
                case slang::TypeReflection::Kind::Scalar:
                    return type->getScalarType() == slang::TypeReflection::Int32 ?
                        ShaderPropertyType::Int : ShaderPropertyType::Float;
                case slang::TypeReflection::Kind::Vector:
                    if (type->getScalarType() == slang::TypeReflection::Int32) {
                        return ShaderPropertyType::Unknown;
                    }
                    switch (type->getColumnCount()) {
                        case 2: return ShaderPropertyType::Vector2;
                        case 3: return ShaderPropertyType::Vector3;
                        case 4: return ShaderPropertyType::Vector4;
                        default: return ShaderPropertyType::Unknown;
                    }
                case slang::TypeReflection::Kind::Matrix:
                    if (type->getRowCount() == 4 && type->getColumnCount() == 4) {
                        return ShaderPropertyType::Matrix4;
                    }
                    return ShaderPropertyType::Unknown;
                default:
                    return ShaderPropertyType::Unknown;
            }
        }

        void ReflectSlangPushConstantFields(slang::VariableLayoutReflection* param,
                                            ShaderLayout* layout) {
            if (!param || !layout) {
                return;
            }

            auto* type_layout = param->getTypeLayout();
            if (!type_layout) {
                return;
            }
            if (type_layout->getFieldCount() == 0 && type_layout->getElementTypeLayout()) {
                type_layout = type_layout->getElementTypeLayout();
            }

            const auto field_count = type_layout->getFieldCount();
            for (unsigned i = 0; i < field_count; ++i) {
                auto* field = type_layout->getFieldByIndex(i);
                if (!field || !field->getName()) {
                    continue;
                }

                ShaderProperty property;
                property.name = field->getName();
                property.type = ToShaderPropertyType(field->getType());
                property.offset = static_cast<uint32_t>(
                    field->getOffset(slang::ParameterCategory::Uniform));
                auto* field_type_layout = field->getTypeLayout();
                if (field_type_layout) {
                    property.size = static_cast<uint32_t>(
                        field_type_layout->getSize(slang::ParameterCategory::Uniform));
                }
                if (property.size == 0) {
                    property.size = ShaderPropertyTypeSize(property.type);
                }
                if (property.size == 0) {
                    continue;
                }

                layout->push_constant_properties.push_back(property);
                layout->push_constant_size = std::max(
                    layout->push_constant_size,
                    property.offset + property.size);
            }

            if (layout->push_constant_size > 0) {
                layout->push_constant_size = (layout->push_constant_size + 15u) & ~15u;
            }
        }

        bool IsTextureResource(slang::TypeReflection* type) {
            if (!type || type->getKind() != slang::TypeReflection::Kind::Resource) {
                return false;
            }

            const auto shape = static_cast<SlangResourceShape>(
                type->getResourceShape() & SLANG_RESOURCE_BASE_SHAPE_MASK);
            return shape == SLANG_TEXTURE_1D ||
                   shape == SLANG_TEXTURE_2D ||
                   shape == SLANG_TEXTURE_3D ||
                   shape == SLANG_TEXTURE_CUBE;
        }

        ShaderTextureDimension GetTextureDimension(
            slang::TypeReflection* type) {
            if (!type || type->getKind() !=
                             slang::TypeReflection::Kind::Resource) {
                return ShaderTextureDimension::Unknown;
            }
            const auto shape = static_cast<SlangResourceShape>(
                type->getResourceShape() & SLANG_RESOURCE_BASE_SHAPE_MASK);
            if (shape == SLANG_TEXTURE_CUBE) {
                return ShaderTextureDimension::TextureCube;
            }
            if (shape == SLANG_TEXTURE_2D) {
                return ShaderTextureDimension::Texture2D;
            }
            return ShaderTextureDimension::Unknown;
        }

        bool IsWritableResource(slang::TypeReflection* type) {
            if (!type || type->getKind() != slang::TypeReflection::Kind::Resource) {
                return false;
            }

            const SlangResourceAccess access = type->getResourceAccess();
            return access == SLANG_RESOURCE_ACCESS_READ_WRITE ||
                   access == SLANG_RESOURCE_ACCESS_RASTER_ORDERED ||
                   access == SLANG_RESOURCE_ACCESS_APPEND ||
                   access == SLANG_RESOURCE_ACCESS_CONSUME ||
                   access == SLANG_RESOURCE_ACCESS_WRITE;
        }

        bool ToRHIShaderStage(SlangStage stage, RHIShaderStage* out_stage) {
            if (!out_stage) {
                return false;
            }
            switch (stage) {
                case SLANG_STAGE_VERTEX:
                    *out_stage = RHIShaderStage::Vertex;
                    return true;
                case SLANG_STAGE_FRAGMENT:
                    *out_stage = RHIShaderStage::Fragment;
                    return true;
                case SLANG_STAGE_COMPUTE:
                    *out_stage = RHIShaderStage::Compute;
                    return true;
                default:
                    return false;
            }
        }

        bool ReadShaderSource(const std::string& file_path, std::string* out_source) {
            if (!out_source) {
                return false;
            }
            std::ifstream file(file_path);
            if (!file) {
                return false;
            }
            *out_source = std::string(
                (std::istreambuf_iterator<char>(file)),
                std::istreambuf_iterator<char>());
            return true;
        }

        bool ReflectShaderLayoutWithSlang(const std::string& file_path,
                                          const std::string& entry_point,
                                          ShaderLayout* out_layout,
                                          RHIShaderStage* out_stage) {
            if (!out_layout || !out_stage) {
                return false;
            }

            std::string source;
            if (!ReadShaderSource(file_path, &source)) {
                SPDLOG_ERROR("Unable to read shader source for Slang reflection: {}", file_path);
                return false;
            }

            Slang::ComPtr<slang::IGlobalSession> global_session;
            if (SLANG_FAILED(slang::createGlobalSession(global_session.writeRef())) || !global_session) {
                SPDLOG_ERROR("Failed to create Slang global session");
                return false;
            }

            slang::TargetDesc target_desc;
            target_desc.format = SLANG_SPIRV;
            target_desc.profile = global_session->findProfile("spirv_1_5");

            const std::filesystem::path shader_path(file_path);
            const std::string search_path = shader_path.parent_path().string();
            const char* search_paths[] = {search_path.c_str()};

            slang::SessionDesc session_desc;
            session_desc.targets = &target_desc;
            session_desc.targetCount = 1;
            session_desc.searchPaths = search_paths;
            session_desc.searchPathCount = 1;

            Slang::ComPtr<slang::ISession> session;
            if (SLANG_FAILED(global_session->createSession(session_desc, session.writeRef())) || !session) {
                SPDLOG_ERROR("Failed to create Slang reflection session for {}", file_path);
                return false;
            }

            Slang::ComPtr<slang::IBlob> diagnostics;
            std::string module_name = shader_path.stem().string();
            std::replace(module_name.begin(), module_name.end(), '.', '_');
            slang::IModule* module = session->loadModuleFromSourceString(
                module_name.c_str(),
                file_path.c_str(),
                source.c_str(),
                diagnostics.writeRef());
            if (!module) {
                if (diagnostics) {
                    SPDLOG_ERROR("Slang reflection load failed for {}: {}", file_path, BlobText(diagnostics.get()));
                } else {
                    SPDLOG_ERROR("Slang reflection load failed for {}", file_path);
                }
                return false;
            }

            Slang::ComPtr<slang::IEntryPoint> entry;
            if (SLANG_FAILED(module->findEntryPointByName(entry_point.c_str(), entry.writeRef())) || !entry) {
                SPDLOG_ERROR("Entry point '{}' not found in shader {}", entry_point, file_path);
                return false;
            }

            slang::IComponentType* components[] = {module, entry.get()};
            Slang::ComPtr<slang::IComponentType> composite;
            diagnostics.setNull();
            if (SLANG_FAILED(session->createCompositeComponentType(
                    components, 2, composite.writeRef(), diagnostics.writeRef())) || !composite) {
                if (diagnostics) {
                    SPDLOG_ERROR("Failed to compose Slang shader {}: {}", file_path, BlobText(diagnostics.get()));
                }
                return false;
            }

            Slang::ComPtr<slang::IComponentType> linked;
            diagnostics.setNull();
            if (SLANG_FAILED(composite->link(linked.writeRef(), diagnostics.writeRef())) || !linked) {
                if (diagnostics) {
                    SPDLOG_ERROR("Failed to link Slang shader {}: {}", file_path, BlobText(diagnostics.get()));
                }
                return false;
            }

            diagnostics.setNull();
            slang::ProgramLayout* program_layout = linked->getLayout(0, diagnostics.writeRef());
            if (!program_layout) {
                if (diagnostics) {
                    SPDLOG_ERROR("Failed to get Slang reflection layout for {}: {}", file_path, BlobText(diagnostics.get()));
                } else {
                    SPDLOG_ERROR("Failed to get Slang reflection layout for {}", file_path);
                }
                return false;
            }

            auto* entry_layout = program_layout->findEntryPointByName(entry_point.c_str());
            if (!entry_layout) {
                SPDLOG_ERROR("Slang reflection layout missing entry point '{}' in {}", entry_point, file_path);
                return false;
            }

            RHIShaderStage stage = RHIShaderStage::Vertex;
            if (!ToRHIShaderStage(entry_layout->getStage(), &stage)) {
                SPDLOG_ERROR("Unsupported shader stage {} in {}", static_cast<uint32_t>(entry_layout->getStage()), file_path);
                return false;
            }

            const uint32_t stage_flags = StageFlagsForRHIShaderStage(stage);
            ShaderLayout layout;
            layout.push_constant_stage_flags = stage_flags;

            const unsigned parameter_count = program_layout->getParameterCount();
            std::unordered_set<uint32_t> descriptor_keys;
            for (unsigned i = 0; i < parameter_count; ++i) {
                auto* param = program_layout->getParameterByIndex(i);
                if (!param || !param->getName()) {
                    continue;
                }

                const auto category = param->getCategory();
                if (category == slang::ParameterCategory::PushConstantBuffer) {
                    ReflectSlangPushConstantFields(param, &layout);
                    continue;
                }

                auto* param_type = param->getType();
                if (category == slang::ParameterCategory::DescriptorTableSlot &&
                    param_type && param_type->getKind() == slang::TypeReflection::Kind::SamplerState) {
                    continue;
                }

                ShaderDescriptorBinding descriptor;
                descriptor.name = param->getName();
                descriptor.binding = param->getBindingIndex();
                descriptor.set = static_cast<uint32_t>(
                    param->getBindingSpace(slang::ParameterCategory::RegisterSpace));
                descriptor.descriptor_count = 1;
                descriptor.stage_flags = stage_flags;

                if (category == slang::ParameterCategory::DescriptorTableSlot &&
                    param_type &&
                    param_type->getKind() == slang::TypeReflection::Kind::ConstantBuffer) {
                    descriptor.descriptor_type = RHIDescriptorType::UniformBuffer;
                } else if (category == slang::ParameterCategory::ShaderResource ||
                           category == slang::ParameterCategory::DescriptorTableSlot) {
                    if (IsWritableResource(param_type)) {
                        descriptor.descriptor_type = RHIDescriptorType::StorageBuffer;
                    } else {
                        descriptor.descriptor_type = RHIDescriptorType::CombinedImageSampler;
                    }
                    if (!IsTextureResource(param_type) && !IsWritableResource(param_type)) {
                        descriptor.descriptor_type = RHIDescriptorType::StorageBuffer;
                    }
                    if (descriptor.descriptor_type != RHIDescriptorType::CombinedImageSampler) {
                        uint32_t key = (descriptor.set << 16) | descriptor.binding;
                        if (descriptor_keys.insert(key).second) {
                            layout.descriptor_bindings.push_back(std::move(descriptor));
                        }
                        continue;
                    }

                    descriptor.descriptor_type = RHIDescriptorType::CombinedImageSampler;
                    descriptor.texture_dimension =
                        GetTextureDimension(param_type);
                    ShaderTextureBinding texture_binding;
                    texture_binding.name = descriptor.name;
                    texture_binding.binding = descriptor.binding;
                    texture_binding.set = descriptor.set;
                    layout.texture_bindings.push_back(texture_binding);
                } else if (category == slang::ParameterCategory::ConstantBuffer) {
                    descriptor.descriptor_type = RHIDescriptorType::UniformBuffer;
                } else if (category == slang::ParameterCategory::UnorderedAccess) {
                    descriptor.descriptor_type = RHIDescriptorType::StorageBuffer;
                } else {
                    continue;
                }

                uint32_t key = (descriptor.set << 16) | descriptor.binding;
                if (descriptor_keys.insert(key).second) {
                    layout.descriptor_bindings.push_back(std::move(descriptor));
                }
            }

            *out_layout = std::move(layout);
            *out_stage = stage;
            return true;
        }
    }

    Renderer::Renderer() {
        SPDLOG_INFO("Renderer constructed");
    }

    Renderer::~Renderer() {
        SPDLOG_INFO("Renderer destroyed");
    }

    bool Renderer::Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
        if (!device || !swapchain) {
            SPDLOG_ERROR("Invalid device or swapchain for renderer initialization");
            return false;
        }

        device_ = device;
        swapchain_ = swapchain;

        // Create descriptor pool via RHI abstraction
        descriptor_pool_ = CreateRHIDescriptorPool(
            device_,
            256,
            {RHIDescriptorType::CombinedImageSampler,
             RHIDescriptorType::UniformBuffer,
             RHIDescriptorType::StorageBuffer}
        );
        if (!descriptor_pool_) {
            SPDLOG_ERROR("Failed to create descriptor pool");
            return false;
        }

        // Initialize default vertex layout
        CreateDefaultVertexLayout(default_vertex_binding_, default_vertex_attributes_);
        default_layout_initialized_ = true;

        const glm::mat4 identity_joint(1.0f);
        default_skinning_buffer_ = CreateBuffer(
            sizeof(identity_joint), RHIBufferUsage::Storage, &identity_joint);
        if (default_skinning_buffer_ == INVALID_BUFFER) {
            SPDLOG_ERROR("Failed to create default skinning buffer");
            return false;
        }

        const uint8_t white_pixel[4] = {255, 255, 255, 255};
        fallback_texture_2d_ = CreateRHITexture(
            device_, 1, 1, RHITextureFormat::R8G8B8A8_UNORM,
            RHITextureUsage::Sampled, white_pixel);
        CubeMapFaceData fallback_faces[6];
        for (auto& face : fallback_faces) {
            face.data = white_pixel;
            face.width = 1;
            face.height = 1;
        }
        fallback_texture_cube_ = CreateRHICubeMap(
            device_, 1, RHITextureFormat::R8G8B8A8_UNORM,
            RHITextureUsage::Sampled, 1, fallback_faces);
        RHISamplerDesc fallback_sampler_desc;
        fallback_sampler_desc.min_filter = RHISamplerFilter::Linear;
        fallback_sampler_desc.mag_filter = RHISamplerFilter::Linear;
        fallback_sampler_desc.address_mode_u =
            RHISamplerAddressMode::ClampToEdge;
        fallback_sampler_desc.address_mode_v =
            RHISamplerAddressMode::ClampToEdge;
        fallback_sampler_desc.address_mode_w =
            RHISamplerAddressMode::ClampToEdge;
        fallback_sampler_ = CreateRHISampler(device_, fallback_sampler_desc);
        if (!fallback_texture_2d_ || !fallback_texture_cube_ ||
            !fallback_sampler_) {
            SPDLOG_ERROR("Failed to create fallback texture resources");
            return false;
        }

        SPDLOG_INFO("Renderer initialized successfully");
        return true;
    }

    void Renderer::Cleanup() {
        descriptor_pool_.reset();
        fallback_sampler_.reset();
        fallback_texture_cube_.reset();
        fallback_texture_2d_.reset();

        for (auto& [handle, resource] : pipelines_) {
            resource.pipeline.reset();
        }
        pipelines_.clear();
        pipeline_cache_.clear();

        for (auto& [handle, resource] : meshes_) {
            resource.vertex_buffer.reset();
            resource.index_buffer.reset();
        }
        meshes_.clear();

        for (auto& [handle, resource] : shaders_) {
            resource.shader.reset();
        }
        shaders_.clear();

        textures_.clear();
        buffers_.clear();
        default_skinning_buffer_ = INVALID_BUFFER;
        pending_draws_.clear();
        frame_descriptor_sets_.clear();

        device_ = nullptr;
        swapchain_ = nullptr;
        default_layout_initialized_ = false;

        SPDLOG_DEBUG("Renderer resources cleaned up");
    }

    void Renderer::ResetDescriptorPool(uint32_t frame_index) {
        current_frame_slot_ = frame_index;
        // Free all descriptor sets that were allocated for the given frame slot.
        // By the time this is called (after fence wait), the GPU has finished
        // executing the command buffer that used these sets.
        if (frame_index < frame_descriptor_sets_.size()) {
            if (descriptor_pool_) {
                for (void* ds : frame_descriptor_sets_[frame_index]) {
                    descriptor_pool_->FreeDescriptorSet(ds);
                }
            }
            frame_descriptor_sets_[frame_index].clear();
        }
    }

    void Renderer::WaitIdle() {
        if (device_) {
            device_->WaitIdle();
        }
    }

    ShaderHandle Renderer::LoadShader(const std::string& file_path, const std::string& entry_point) {
        if (!device_) {
            SPDLOG_ERROR("Renderer not initialized");
            return INVALID_SHADER;
        }

        std::string spv_path = file_path;
        size_t ext_pos = spv_path.find_last_of('.');
        if (ext_pos != std::string::npos) {
            spv_path.replace(ext_pos, std::string::npos, ".spv");
        } else {
            spv_path += ".spv";
        }

        ShaderLayout layout;
        RHIShaderStage stage = RHIShaderStage::Vertex;
        if (!ReflectShaderLayout(file_path, entry_point, &layout, &stage)) {
            SPDLOG_ERROR("Failed to reflect shader with Slang: {}", file_path);
            return INVALID_SHADER;
        }

        auto shader = CreateRHIShader(device_, spv_path, stage);
        if (!shader) {
            SPDLOG_ERROR("Failed to load shader: {}", spv_path);
            return INVALID_SHADER;
        }

        ShaderHandle handle = next_shader_id_++;
        shaders_[handle] = ShaderResource{
            .shader = std::move(shader),
            .source_path = file_path,
            .entry_point = entry_point,
            .layout = std::move(layout)
        };

        SPDLOG_DEBUG("Shader loaded: {} (handle={})", file_path, handle);
        return handle;
    }

    void Renderer::DestroyShader(ShaderHandle shader) {
        auto it = shaders_.find(shader);
        if (it != shaders_.end()) {
            it->second.shader.reset();
            shaders_.erase(it);
            SPDLOG_DEBUG("Shader destroyed: handle={}", shader);
        }
    }

    MeshHandle Renderer::CreateMesh(const MeshData& mesh_data) {
        if (!device_ || mesh_data.vertices.empty()) {
            return INVALID_MESH;
        }

        size_t vertex_buffer_size = sizeof(Vertex) * mesh_data.vertices.size();
        auto vertex_buffer = CreateRHIBuffer(
            device_,
            vertex_buffer_size,
            RHIBufferUsage::Vertex,
            mesh_data.vertices.data()
        );

        if (!vertex_buffer) {
            SPDLOG_ERROR("Failed to create vertex buffer");
            return INVALID_MESH;
        }

        std::unique_ptr<IRHIBuffer> index_buffer;
        uint32_t index_count = 0;

        if (!mesh_data.indices.empty()) {
            size_t index_buffer_size = sizeof(uint32_t) * mesh_data.indices.size();
            index_buffer = CreateRHIBuffer(
                device_,
                index_buffer_size,
                RHIBufferUsage::Index,
                mesh_data.indices.data()
            );

            if (index_buffer) {
                index_count = static_cast<uint32_t>(mesh_data.indices.size());
            }
        }

        MeshHandle handle = next_mesh_id_++;
        meshes_[handle] = MeshResource{
            .vertex_buffer = std::move(vertex_buffer),
            .index_buffer = std::move(index_buffer),
            .vertex_count = static_cast<uint32_t>(mesh_data.vertices.size()),
            .index_count = index_count
        };

        SPDLOG_DEBUG("Mesh created: {} vertices, {} indices (handle={})",
                     mesh_data.vertices.size(), index_count, handle);
        return handle;
    }

    void Renderer::DestroyMesh(MeshHandle mesh) {
        auto it = meshes_.find(mesh);
        if (it != meshes_.end()) {
            it->second.vertex_buffer.reset();
            it->second.index_buffer.reset();
            meshes_.erase(it);
            SPDLOG_DEBUG("Mesh destroyed: handle={}", mesh);
        }
    }

    PipelineHandle Renderer::CreateGraphicsPipeline(ShaderHandle vertex_shader, ShaderHandle fragment_shader) {
        GraphicsPipelineDesc desc;
        desc.vertex_shader = vertex_shader;
        desc.fragment_shader = fragment_shader;
        return CreateGraphicsPipeline(desc);
    }

    std::unique_ptr<IRHIPipeline> Renderer::CreateGraphicsRHIPipeline(
        const GraphicsPipelineDesc& pipeline_desc,
        const ShaderLayout& pipeline_layout) {
        const auto vs_it = shaders_.find(pipeline_desc.vertex_shader);
        const auto fs_it = shaders_.find(pipeline_desc.fragment_shader);
        if (vs_it == shaders_.end() || !vs_it->second.shader ||
            (pipeline_desc.fragment_shader != INVALID_SHADER &&
             (fs_it == shaders_.end() || !fs_it->second.shader))) {
            return nullptr;
        }

        RHIPipelineDesc desc;
        desc.vertex_shader = vs_it->second.shader.get();
        desc.fragment_shader =
            pipeline_desc.fragment_shader != INVALID_SHADER ?
                fs_it->second.shader.get() : nullptr;
        desc.vertex_bindings.push_back(default_vertex_binding_);
        desc.vertex_attributes = default_vertex_attributes_;
        desc.topology = pipeline_desc.topology;
        desc.polygon_mode = pipeline_desc.polygon_mode;
        desc.cull_mode = pipeline_desc.cull_mode;
        desc.front_face = pipeline_desc.front_face;
        desc.color_write_mask = pipeline_desc.color_write_mask;
        desc.dynamic_states = pipeline_desc.dynamic_states;
        desc.push_constant_size = pipeline_layout.push_constant_size;
        desc.push_constant_stage_flags =
            pipeline_layout.push_constant_stage_flags;
        desc.color_attachment_format =
            pipeline_desc.color_attachment_format;
        desc.color_attachment_count = pipeline_desc.color_attachment_count;
        desc.depth_attachment_format =
            pipeline_desc.depth_attachment_format;
        desc.depth_test_enable = pipeline_desc.depth_test_enable;
        desc.depth_write_enable = pipeline_desc.depth_write_enable;
        desc.depth_compare_op =
            ToRHIDepthCompareOp(pipeline_desc.depth_compare_op);
        desc.blend_enable = pipeline_desc.blend_enable;
        desc.source_color_blend_factor =
            ToRHIBlendFactor(pipeline_desc.source_color_blend_factor);
        desc.destination_color_blend_factor =
            ToRHIBlendFactor(pipeline_desc.destination_color_blend_factor);
        desc.color_blend_op = ToRHIBlendOp(pipeline_desc.color_blend_op);
        desc.source_alpha_blend_factor =
            ToRHIBlendFactor(pipeline_desc.source_alpha_blend_factor);
        desc.destination_alpha_blend_factor =
            ToRHIBlendFactor(pipeline_desc.destination_alpha_blend_factor);
        desc.alpha_blend_op = ToRHIBlendOp(pipeline_desc.alpha_blend_op);
        for (const auto& binding : pipeline_layout.descriptor_bindings) {
            desc.descriptor_bindings.push_back({
                .set = binding.set,
                .binding = binding.binding,
                .descriptor_type = binding.descriptor_type,
                .descriptor_count = binding.descriptor_count,
                .stage_flags = binding.stage_flags,
            });
        }
        return CreateRHIPipeline(device_, desc);
    }

    PipelineHandle Renderer::CreateGraphicsPipeline(const GraphicsPipelineDesc& pipeline_desc) {
        if (!device_) {
            return INVALID_PIPELINE;
        }

        const std::string cache_key = BuildPipelineCacheKey(pipeline_desc);
        auto cache_it = pipeline_cache_.find(cache_key);
        if (cache_it != pipeline_cache_.end()) {
            auto pipeline_it = pipelines_.find(cache_it->second);
            if (pipeline_it != pipelines_.end()) {
                return cache_it->second;
            }
            pipeline_cache_.erase(cache_it);
        }

        auto vs_it = shaders_.find(pipeline_desc.vertex_shader);
        auto fs_it = shaders_.find(pipeline_desc.fragment_shader);

        if (vs_it == shaders_.end() ||
            (pipeline_desc.fragment_shader != INVALID_SHADER &&
             fs_it == shaders_.end())) {
            SPDLOG_ERROR("Invalid shader handles for pipeline creation");
            return INVALID_PIPELINE;
        }

        if (!vs_it->second.shader ||
            (pipeline_desc.fragment_shader != INVALID_SHADER &&
             !fs_it->second.shader)) {
            SPDLOG_ERROR("Invalid shaders for pipeline creation");
            return INVALID_PIPELINE;
        }

        ShaderLayout pipeline_layout = pipeline_desc.fragment_shader != INVALID_SHADER ?
            MergeShaderLayouts(vs_it->second.layout, fs_it->second.layout) :
            vs_it->second.layout;
        auto pipeline =
            CreateGraphicsRHIPipeline(pipeline_desc, pipeline_layout);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            SPDLOG_ERROR("Failed to create graphics pipeline");
            return INVALID_PIPELINE;
        }

        PipelineHandle handle = next_pipeline_id_++;
        pipelines_[handle] = PipelineResource{
            .pipeline = std::move(pipeline),
            .vertex_shader = pipeline_desc.vertex_shader,
            .fragment_shader = pipeline_desc.fragment_shader,
            .compute_shader = INVALID_SHADER,
            .layout = std::move(pipeline_layout),
            .graphics_desc = pipeline_desc,
            .blend_enable = pipeline_desc.blend_enable,
            .topology = pipeline_desc.topology
        };
        pipeline_cache_[cache_key] = handle;

        SPDLOG_DEBUG("Pipeline created (handle={})", handle);
        return handle;
    }

    IRHIPipeline* Renderer::ResolveGraphicsPipeline(
        PipelineResource* resource, RHITextureFormat color_format,
        bool has_depth) {
        if (!resource || resource->compute_shader != INVALID_SHADER) {
            return nullptr;
        }
        GraphicsPipelineDesc desc = resource->graphics_desc;
        desc.color_attachment_format = ToRenderFormat(color_format);
        if (!has_depth) {
            desc.depth_attachment_format = 0;
            desc.depth_test_enable = false;
            desc.depth_write_enable = false;
        }
        if (desc.color_attachment_format ==
                resource->graphics_desc.color_attachment_format &&
            desc.depth_attachment_format ==
                resource->graphics_desc.depth_attachment_format) {
            return resource->pipeline.get();
        }
        const uint64_t key =
            (static_cast<uint64_t>(desc.color_attachment_format) << 32) |
            desc.depth_attachment_format;
        auto variant = resource->variants.find(key);
        if (variant != resource->variants.end()) {
            return variant->second.get();
        }
        auto pipeline = CreateGraphicsRHIPipeline(desc, resource->layout);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            return nullptr;
        }
        IRHIPipeline* result = pipeline.get();
        resource->variants.emplace(key, std::move(pipeline));
        return result;
    }

    PipelineHandle Renderer::CreateComputePipeline(ShaderHandle compute_shader) {
        if (!device_) return INVALID_PIPELINE;
        auto shader_it = shaders_.find(compute_shader);
        if (shader_it == shaders_.end() || !shader_it->second.shader ||
            shader_it->second.shader->GetStage() != RHIShaderStage::Compute) {
            SPDLOG_ERROR("Invalid compute shader handle");
            return INVALID_PIPELINE;
        }

        RHIPipelineDesc desc;
        desc.compute_shader = shader_it->second.shader.get();
        desc.push_constant_size = shader_it->second.layout.push_constant_size;
        desc.push_constant_stage_flags =
            shader_it->second.layout.push_constant_stage_flags;
        for (const auto& binding : shader_it->second.layout.descriptor_bindings) {
            desc.descriptor_bindings.push_back({
                .set = binding.set,
                .binding = binding.binding,
                .descriptor_type = binding.descriptor_type,
                .descriptor_count = binding.descriptor_count,
                .stage_flags = binding.stage_flags,
            });
        }

        auto pipeline = CreateRHIPipeline(device_, desc);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            SPDLOG_ERROR("Failed to create compute pipeline");
            return INVALID_PIPELINE;
        }

        const PipelineHandle handle = next_pipeline_id_++;
        pipelines_[handle] = {
            .pipeline = std::move(pipeline),
            .vertex_shader = INVALID_SHADER,
            .fragment_shader = INVALID_SHADER,
            .compute_shader = compute_shader,
            .layout = shader_it->second.layout,
        };
        SPDLOG_DEBUG("Compute pipeline created (handle={})", handle);
        return handle;
    }

    BufferHandle Renderer::CreateBuffer(size_t size, RHIBufferUsage usage,
                                        const void* data) {
        auto buffer = CreateRHIBuffer(device_, size, usage, data);
        if (!buffer || !buffer->GetNativeHandle()) return INVALID_BUFFER;
        const BufferHandle handle = next_buffer_id_++;
        buffers_[handle] = {.buffer = std::move(buffer)};
        return handle;
    }

    bool Renderer::UpdateBuffer(BufferHandle buffer, const void* data,
                                size_t size, size_t offset) {
        auto it = buffers_.find(buffer);
        return it != buffers_.end() && it->second.buffer &&
            it->second.buffer->UpdateData(data, size, offset);
    }

    InstanceBufferHandle Renderer::CreateInstanceBuffer(
        const std::vector<InstanceData>& instances) {
        if (instances.empty()) {
            return INVALID_INSTANCE_BUFFER;
        }
        return CreateBuffer(
            sizeof(InstanceData) * instances.size(),
            RHIBufferUsage::Storage, instances.data());
    }

    bool Renderer::UpdateInstanceBuffer(
        InstanceBufferHandle buffer,
        const std::vector<InstanceData>& instances) {
        if (buffer == INVALID_INSTANCE_BUFFER || instances.empty()) {
            return false;
        }
        return UpdateBuffer(
            buffer, instances.data(),
            sizeof(InstanceData) * instances.size());
    }

    void Renderer::DestroyInstanceBuffer(InstanceBufferHandle buffer) {
        if (buffer != INVALID_INSTANCE_BUFFER) {
            DestroyBuffer(buffer);
        }
    }

    void Renderer::DestroyBuffer(BufferHandle buffer) {
        buffers_.erase(buffer);
    }

    void Renderer::DestroyPipeline(PipelineHandle pipeline) {
        auto it = pipelines_.find(pipeline);
        if (it != pipelines_.end()) {
            it->second.pipeline.reset();
            pipelines_.erase(it);
            for (auto cache_it = pipeline_cache_.begin(); cache_it != pipeline_cache_.end();) {
                if (cache_it->second == pipeline) {
                    cache_it = pipeline_cache_.erase(cache_it);
                } else {
                    ++cache_it;
                }
            }
            SPDLOG_DEBUG("Pipeline destroyed: handle={}", pipeline);
        }
    }

    TextureHandle Renderer::RegisterTexture(IRHITexture* texture, IRHISampler* sampler) {
        if (!texture || !sampler) {
            SPDLOG_ERROR("Invalid texture or sampler for registration");
            return INVALID_TEXTURE;
        }

        TextureHandle handle = next_texture_id_++;
        textures_[handle] = TextureResource{
            .rhi_texture = texture,
            .rhi_sampler = sampler
        };

        SPDLOG_DEBUG("Texture registered (handle={})", handle);
        return handle;
    }

    TextureHandle Renderer::CreateRenderTexture(
        const RenderTextureDesc& desc) {
        if (!device_ || desc.width == 0 || desc.height == 0) {
            return INVALID_TEXTURE;
        }
        const bool depth = desc.format == RHITextureFormat::D32_SFLOAT;
        RHITextureUsage usage = depth ?
            RHITextureUsage::DepthAttachment :
            RHITextureUsage::ColorAttachment;
        if (desc.sampled) {
            usage = usage | RHITextureUsage::Sampled;
        }
        auto texture = CreateRHITexture(
            device_, desc.width, desc.height, desc.format, usage);
        RHISamplerDesc sampler_desc;
        sampler_desc.min_filter = desc.filter;
        sampler_desc.mag_filter = desc.filter;
        sampler_desc.address_mode_u = desc.address_mode;
        sampler_desc.address_mode_v = desc.address_mode;
        sampler_desc.address_mode_w = desc.address_mode;
        auto sampler = CreateRHISampler(device_, sampler_desc);
        if (!texture || !sampler) {
            return INVALID_TEXTURE;
        }

        TextureResource resource;
        resource.rhi_texture = texture.get();
        resource.rhi_sampler = sampler.get();
        resource.owned_texture = std::move(texture);
        resource.owned_sampler = std::move(sampler);
        resource.render_desc = desc;
        resource.render_texture = true;
        const TextureHandle handle = next_texture_id_++;
        textures_[handle] = std::move(resource);
        return handle;
    }

    bool Renderer::ResizeRenderTexture(
        TextureHandle texture, uint32_t width, uint32_t height) {
        auto it = textures_.find(texture);
        if (it == textures_.end() || !it->second.render_texture ||
            width == 0 || height == 0) {
            return false;
        }
        RenderTextureDesc desc = it->second.render_desc;
        if (desc.width == width && desc.height == height) {
            return true;
        }
        desc.width = width;
        desc.height = height;
        const bool depth = desc.format == RHITextureFormat::D32_SFLOAT;
        RHITextureUsage usage = depth ?
            RHITextureUsage::DepthAttachment :
            RHITextureUsage::ColorAttachment;
        if (desc.sampled) {
            usage = usage | RHITextureUsage::Sampled;
        }
        auto replacement = CreateRHITexture(
            device_, width, height, desc.format, usage);
        if (!replacement) {
            return false;
        }
        it->second.owned_texture = std::move(replacement);
        it->second.rhi_texture = it->second.owned_texture.get();
        it->second.render_desc = desc;
        return true;
    }

    bool Renderer::GetTextureInfo(
        TextureHandle texture, TextureInfo* info) const {
        if (!info) {
            return false;
        }
        const auto it = textures_.find(texture);
        if (it == textures_.end() || !it->second.rhi_texture) {
            return false;
        }
        info->width = it->second.rhi_texture->GetWidth();
        info->height = it->second.rhi_texture->GetHeight();
        info->format = it->second.rhi_texture->GetFormat();
        info->render_texture = it->second.render_texture;
        info->depth = info->format == RHITextureFormat::D32_SFLOAT;
        return true;
    }

    void Renderer::DestroyTexture(TextureHandle texture) {
        auto it = textures_.find(texture);
        if (it != textures_.end()) {
            textures_.erase(it);
            SPDLOG_DEBUG("Texture destroyed: handle={}", texture);
        }
    }

    uint32_t Renderer::GetRenderWidth() const {
        return swapchain_ ? swapchain_->GetWidth() : 0;
    }

    uint32_t Renderer::GetRenderHeight() const {
        return swapchain_ ? swapchain_->GetHeight() : 0;
    }

    RHITextureFormat Renderer::GetBackbufferFormat() const {
        return swapchain_ ? swapchain_->GetColorFormat() :
            RHITextureFormat::B8G8R8A8_SRGB;
    }

    IRHITexture* Renderer::ResolveTexture(TextureHandle texture) const {
        const auto it = textures_.find(texture);
        return it != textures_.end() ? it->second.rhi_texture : nullptr;
    }

    RHITextureFormat Renderer::ResolveTargetFormat(
        TextureHandle texture) const {
        if (texture == BACKBUFFER_TEXTURE) {
            return GetBackbufferFormat();
        }
        IRHITexture* target = ResolveTexture(texture);
        return target ? target->GetFormat() :
            RHITextureFormat::R8G8B8A8_UNORM;
    }

    void Renderer::BindMaterialResources(
        IRHICommandBuffer* command_buffer,
        const MaterialParameters& material,
        const PipelineResource& pipeline_resource,
        IRHIPipeline* pipeline,
        bool use_environment_fallback) {
        if (!pipeline) {
            return;
        }
        void* pipeline_layout = pipeline->GetNativePipelineLayout();
        if (!pipeline_layout || pipeline_resource.layout.descriptor_bindings.empty()) return;

        std::unordered_map<uint32_t, void*> descriptor_sets_by_set;
        std::unordered_set<uint32_t> bound_sets;

        auto resolve_texture = [&](const std::string& name) {
            TextureHandle texture_handle = material.GetTexture(name);
            if (texture_handle != INVALID_TEXTURE) {
                return texture_handle;
            }
            if (!use_environment_fallback) return INVALID_TEXTURE;
            if (name == "gIrradianceMap") return current_frame_data_.environment.irradiance;
            if (name == "gPrefilteredMap") return current_frame_data_.environment.prefiltered;
            if (name == "gBRDFLUT") return current_frame_data_.environment.brdf_lut;
            if (name == "gSkybox" || name == "gSkyboxMap" || name == "gEnvironmentMap") {
                return current_frame_data_.environment.skybox;
            }
            return INVALID_TEXTURE;
        };

        auto allocate_set = [&](uint32_t set) -> void* {
            void*& descriptor_set = descriptor_sets_by_set[set];
            if (descriptor_set) return descriptor_set;
            void* layout =
                pipeline->GetNativeDescriptorSetLayout(set);
            if (!layout) return nullptr;
            descriptor_set =
                descriptor_pool_->AllocateDescriptorSetWithRawLayout(layout);
            if (descriptor_set) {
                if (current_frame_slot_ >= frame_descriptor_sets_.size()) {
                    frame_descriptor_sets_.resize(current_frame_slot_ + 1);
                }
                frame_descriptor_sets_[current_frame_slot_].push_back(descriptor_set);
            }
            return descriptor_set;
        };

        for (const auto& binding : pipeline_resource.layout.descriptor_bindings) {
            void* descriptor_set = nullptr;
            if (binding.descriptor_type == RHIDescriptorType::CombinedImageSampler) {
                const TextureHandle texture_handle = resolve_texture(binding.name);
                auto texture_it = textures_.find(texture_handle);
                IRHITexture* texture = nullptr;
                IRHISampler* sampler = nullptr;
                if (texture_handle != INVALID_TEXTURE &&
                    texture_it != textures_.end()) {
                    texture = texture_it->second.rhi_texture;
                    sampler = texture_it->second.rhi_sampler;
                }
                if (!texture || !sampler) {
                    texture =
                        binding.texture_dimension ==
                                ShaderTextureDimension::TextureCube
                            ? fallback_texture_cube_.get()
                            : fallback_texture_2d_.get();
                    sampler = fallback_sampler_.get();
                }
                if (!texture || !sampler) {
                    continue;
                }
                descriptor_set = allocate_set(binding.set);
                if (!descriptor_set) continue;
                descriptor_pool_->WriteImageSampler(
                    descriptor_set, binding.binding, texture, sampler);
            } else {
                auto material_buffer = material.GetBuffers().find(binding.name);
                MaterialBufferBinding buffer_binding;
                if (material_buffer != material.GetBuffers().end()) {
                    buffer_binding = material_buffer->second;
                } else if (binding.name == "gJointMatrices") {
                    buffer_binding.buffer = default_skinning_buffer_;
                    buffer_binding.range = sizeof(glm::mat4);
                } else {
                    continue;
                }
                auto buffer_it = buffers_.find(buffer_binding.buffer);
                if (buffer_it == buffers_.end() || !buffer_it->second.buffer) continue;
                descriptor_set = allocate_set(binding.set);
                if (!descriptor_set) continue;
                descriptor_pool_->WriteBuffer(
                    descriptor_set, binding.binding, buffer_it->second.buffer.get(),
                    buffer_binding.offset, buffer_binding.range,
                    binding.descriptor_type);
            }
            if (descriptor_set) bound_sets.insert(binding.set);
        }

        for (uint32_t set : bound_sets) {
            command_buffer->BindDescriptorSet(
                pipeline_layout, descriptor_sets_by_set[set],
                pipeline->GetBindPoint(), set);
        }
    }

    bool Renderer::DispatchCompute(IRHICommandBuffer* command_buffer,
                                   PipelineHandle pipeline,
                                   uint32_t group_count_x,
                                   uint32_t group_count_y,
                                   uint32_t group_count_z,
                                   const MaterialParameters& parameters) {
        auto it = pipelines_.find(pipeline);
        if (!command_buffer || it == pipelines_.end() ||
            !it->second.pipeline ||
            it->second.pipeline->GetBindPoint() != RHIPipelineBindPoint::Compute) {
            return false;
        }
        const auto& resource = it->second;
        command_buffer->BindPipeline(
            resource.pipeline->GetNativeHandle(), RHIPipelineBindPoint::Compute);
        BindMaterialResources(
            command_buffer, parameters, resource,
            resource.pipeline.get(), false);
        if (resource.layout.push_constant_size > 0) {
            std::vector<uint8_t> data(resource.layout.push_constant_size, 0);
            ApplyMaterialPushConstants(data, resource.layout, parameters);
            command_buffer->PushConstants(
                resource.pipeline->GetNativePipelineLayout(),
                resource.layout.push_constant_stage_flags,
                0, static_cast<uint32_t>(data.size()), data.data());
        }
        if (!command_buffer->Dispatch(
                group_count_x, group_count_y, group_count_z)) {
            return false;
        }
        return command_buffer->ComputeMemoryBarrier();
    }

    bool Renderer::RenderDepthPass(
        IRHICommandBuffer* command_buffer,
        PipelineHandle pipeline,
        IRHITexture* depth_texture,
        uint32_t layer,
        uint32_t width,
        uint32_t height,
        const std::vector<DrawCall>& draws,
        const MaterialParameters& pass_parameters) {
        if (!command_buffer || !depth_texture ||
            pipelines_.find(pipeline) == pipelines_.end() ||
            !command_buffer->BeginDepthRendering(
                depth_texture, layer, width, height, 1.0f)) {
            return false;
        }
        for (const DrawCall& source : draws) {
            DrawCall draw = source;
            draw.pipeline = pipeline;
            draw.material.MergeFrom(pass_parameters);
            ExecuteDrawCall(
                command_buffer, draw, width, height, RenderViewport{}, nullptr,
                RHITextureFormat::B8G8R8A8_SRGB, true);
        }
        return command_buffer->EndDepthRendering(depth_texture, layer);
    }

    void Renderer::SubmitFrameData(const RenderFrameData& frame_data) {
        current_frame_data_ = frame_data;
        pending_draws_ = frame_data.draws;
    }

    void Renderer::SubmitDraw(const DrawCall& draw_call) {
        pending_draws_.push_back(draw_call);
    }

    bool Renderer::BeginColorPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        TextureHandle color_target, TextureHandle depth_target,
        const glm::vec4& clear_color, uint32_t* width, uint32_t* height) {
        if (!command_buffer || !width || !height) {
            return false;
        }
        const float clear[4] = {
            clear_color.r, clear_color.g, clear_color.b, clear_color.a,
        };
        if (color_target == BACKBUFFER_TEXTURE) {
            *width = swapchain_->GetWidth();
            *height = swapchain_->GetHeight();
            if (depth_target == BACKBUFFER_TEXTURE) {
                command_buffer->SetDepthAttachment(
                    swapchain_->GetDepthImage(),
                    swapchain_->GetDepthImageView());
            } else {
                command_buffer->SetDepthAttachment(nullptr, nullptr);
            }
            return command_buffer->BeginRendering(
                swapchain_->GetNativeImageView(image_index),
                swapchain_->GetNativeImage(image_index),
                *width, *height, clear);
        }

        IRHITexture* color = ResolveTexture(color_target);
        IRHITexture* depth = depth_target == INVALID_TEXTURE ?
            nullptr : ResolveTexture(depth_target);
        if (!color || (depth_target != INVALID_TEXTURE && !depth)) {
            return false;
        }
        *width = color->GetWidth();
        *height = color->GetHeight();
        if (depth &&
            (depth->GetWidth() != *width || depth->GetHeight() != *height)) {
            SPDLOG_ERROR("Render texture color/depth sizes do not match");
            return false;
        }
        return command_buffer->BeginTextureRendering(
            color, depth, *width, *height, clear);
    }

    bool Renderer::EndColorPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        TextureHandle color_target, TextureHandle depth_target) {
        if (color_target == BACKBUFFER_TEXTURE) {
            return command_buffer->EndRendering(
                swapchain_->GetNativeImage(image_index));
        }
        return command_buffer->EndTextureRendering(
            ResolveTexture(color_target),
            depth_target == INVALID_TEXTURE ?
                nullptr : ResolveTexture(depth_target));
    }

    bool Renderer::RenderScenePass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const SceneRenderPassDesc& desc) {
        uint32_t width = 0;
        uint32_t height = 0;
        if (!BeginColorPass(
                command_buffer, image_index, desc.color_target,
                desc.depth_target, desc.clear_color, &width, &height)) {
            return false;
        }
        const RHITextureFormat color_format =
            ResolveTargetFormat(desc.color_target);
        const bool has_depth =
            desc.depth_target != INVALID_TEXTURE;

        auto render_view = [&](const RenderViewport& viewport,
                               LayerMask layer_mask,
                               const FrameParams* frame_override) {
            std::vector<const DrawCall*> visible_draws;
            visible_draws.reserve(pending_draws_.size());
            for (const DrawCall& draw : pending_draws_) {
                if ((draw.layer_mask & layer_mask & desc.layer_mask) != 0) {
                    visible_draws.push_back(&draw);
                }
            }

            auto is_transparent = [this](const DrawCall& draw) {
                const auto pipeline = pipelines_.find(draw.pipeline);
                return pipeline != pipelines_.end() &&
                    pipeline->second.blend_enable;
            };
            std::stable_sort(
                visible_draws.begin(), visible_draws.end(),
                [&](const DrawCall* lhs, const DrawCall* rhs) {
                    const bool lhs_transparent = is_transparent(*lhs);
                    const bool rhs_transparent = is_transparent(*rhs);
                    if (lhs_transparent != rhs_transparent) {
                        return !lhs_transparent;
                    }
                    if (!lhs_transparent) {
                        return false;
                    }
                    const glm::vec3& lhs_camera = frame_override ?
                        frame_override->camera_pos : lhs->frame.camera_pos;
                    const glm::vec3& rhs_camera = frame_override ?
                        frame_override->camera_pos : rhs->frame.camera_pos;
                    const glm::vec3 lhs_delta =
                        lhs->transform.GetWorldPosition() - lhs_camera;
                    const glm::vec3 rhs_delta =
                        rhs->transform.GetWorldPosition() - rhs_camera;
                    return glm::dot(lhs_delta, lhs_delta) >
                        glm::dot(rhs_delta, rhs_delta);
                });

            for (const DrawCall* draw : visible_draws) {
                ExecuteDrawCall(
                    command_buffer, *draw, width, height, viewport,
                    frame_override, color_format, has_depth);
            }
        };

        if (desc.frame_override) {
            render_view(
                RenderViewport{}, desc.layer_mask, desc.frame_override);
        } else if (current_frame_data_.views.empty()) {
            render_view(RenderViewport{}, desc.layer_mask, nullptr);
        } else {
            for (const RenderView& view : current_frame_data_.views) {
                render_view(
                    view.viewport, view.layer_mask, &view.frame);
            }
        }

        if (desc.render_overlay && overlay_callback_) {
            overlay_callback_(command_buffer);
        }
        return EndColorPass(
            command_buffer, image_index,
            desc.color_target, desc.depth_target);
    }

    bool Renderer::RenderFullscreenPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const FullscreenPassDesc& desc) {
        auto pipeline_it = pipelines_.find(desc.pipeline);
        if (pipeline_it == pipelines_.end()) {
            return false;
        }
        PipelineResource& resource = pipeline_it->second;
        IRHIPipeline* pipeline = ResolveGraphicsPipeline(
            &resource, ResolveTargetFormat(desc.color_target), false);
        if (!pipeline) {
            return false;
        }
        uint32_t width = 0;
        uint32_t height = 0;
        if (!BeginColorPass(
                command_buffer, image_index, desc.color_target,
                INVALID_TEXTURE, desc.clear_color, &width, &height)) {
            return false;
        }
        command_buffer->SetViewport(
            0.0f, 0.0f, static_cast<float>(width),
            static_cast<float>(height));
        command_buffer->SetScissor(0, 0, width, height);
        command_buffer->BindPipeline(
            pipeline->GetNativeHandle(), pipeline->GetBindPoint());
        BindMaterialResources(
            command_buffer, desc.material, resource, pipeline, false);
        if (resource.layout.push_constant_size > 0) {
            std::vector<uint8_t> push_data(
                resource.layout.push_constant_size, 0);
            ApplyMaterialPushConstants(
                push_data, resource.layout, desc.material);
            command_buffer->PushConstants(
                pipeline->GetNativePipelineLayout(),
                resource.layout.push_constant_stage_flags,
                0, static_cast<uint32_t>(push_data.size()),
                push_data.data());
        }
        command_buffer->Draw(3, 1, 0, 0);
        if (performance_stats_) {
            performance_stats_->RecordDrawCall(1);
        }
        if (desc.render_overlay && overlay_callback_) {
            overlay_callback_(command_buffer);
        }
        return EndColorPass(
            command_buffer, image_index,
            desc.color_target, INVALID_TEXTURE);
    }

    void Renderer::AddDefaultFramePasses(
        RenderGraph* graph, uint32_t image_index) {
        if (post_processing_ && post_processing_->IsEnabled() &&
            post_processing_->AddRenderGraphPasses(
                *graph, image_index, current_frame_data_)) {
            return;
        }
        graph->AddPass(
            "Main Scene",
            [&](RenderGraphPassBuilder& builder) {
                for (const DrawCall& draw : pending_draws_) {
                    for (const auto& [name, texture] :
                         draw.material.GetTextures()) {
                        (void)name;
                        builder.ReadTexture(texture);
                    }
                }
                builder.ReadTexture(current_frame_data_.environment.skybox);
                builder.ReadTexture(
                    current_frame_data_.environment.irradiance);
                builder.ReadTexture(
                    current_frame_data_.environment.prefiltered);
                builder.ReadTexture(
                    current_frame_data_.environment.brdf_lut);
                builder.WriteBackbuffer();
            },
            [this, image_index](const RenderGraphContext& context) {
                SceneRenderPassDesc desc;
                desc.clear_color = current_frame_data_.clear_color;
                desc.render_overlay = true;
                return RenderScenePass(
                    context.command_buffer, image_index, desc);
            });
    }

    bool Renderer::RenderFrame(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        uint32_t frame_index, RenderGraph* graph) {
        if (!command_buffer || !swapchain_) {
            SPDLOG_ERROR("Invalid command buffer or swapchain");
            return false;
        }

        // Store the frame slot so transient descriptor sets can be freed safely.
        current_frame_slot_ = frame_index;

        // Ensure per-frame descriptor set tracking is sized correctly
        if (frame_index >= frame_descriptor_sets_.size()) {
            frame_descriptor_sets_.resize(frame_index + 1);
        }

        if (!swapchain_->GetNativeImage(image_index) ||
            !swapchain_->GetNativeImageView(image_index)) {
            SPDLOG_ERROR("Invalid swapchain image or view at index {}", image_index);
            return false;
        }
        RenderGraph local_graph;
        RenderGraph* active_graph = graph ? graph : &local_graph;
        AddDefaultFramePasses(active_graph, image_index);
        const bool success = active_graph->Execute({
            .command_buffer = command_buffer,
            .renderer = this,
            .frame_data = &current_frame_data_,
            .image_index = image_index,
            .frame_index = frame_index,
        });
        pending_draws_.clear();
        return success;
    }

    void Renderer::FlushDrawCalls(IRHICommandBuffer* command_buffer, uint32_t image_index) {
        // Legacy compatibility: use frame slot 0
        RenderFrame(command_buffer, image_index, 0);
    }

    void Renderer::ExecuteDrawCall(IRHICommandBuffer* command_buffer,
                                   const DrawCall& draw_call,
                                   uint32_t render_width,
                                   uint32_t render_height,
                                   const RenderViewport& viewport,
                                   const FrameParams* frame_override,
                                   RHITextureFormat color_format,
                                   bool has_depth) {
        auto pipeline_it = pipelines_.find(draw_call.pipeline);
        auto mesh_it = meshes_.find(draw_call.mesh);

        if (pipeline_it == pipelines_.end() || mesh_it == meshes_.end()) {
            SPDLOG_WARN("Invalid pipeline or mesh in draw call");
            return;
        }

        auto& pipeline_resource = pipeline_it->second;
        const auto& mesh_resource = mesh_it->second;
        if (draw_call.instance_count == 0) {
            return;
        }

        IRHIPipeline* pipeline = ResolveGraphicsPipeline(
            &pipeline_resource, color_format, has_depth);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            SPDLOG_ERROR("Pipeline has invalid native handle");
            return;
        }

        const float normalized_x = glm::clamp(viewport.x, 0.0f, 1.0f);
        const float normalized_y = glm::clamp(viewport.y, 0.0f, 1.0f);
        const float normalized_right =
            glm::clamp(viewport.x + viewport.width, normalized_x, 1.0f);
        const float normalized_bottom =
            glm::clamp(viewport.y + viewport.height, normalized_y, 1.0f);
        const uint32_t viewport_x =
            static_cast<uint32_t>(normalized_x * render_width);
        const uint32_t viewport_y =
            static_cast<uint32_t>(normalized_y * render_height);
        const uint32_t viewport_right =
            static_cast<uint32_t>(normalized_right * render_width);
        const uint32_t viewport_bottom =
            static_cast<uint32_t>(normalized_bottom * render_height);
        const uint32_t viewport_width =
            std::max(1u, viewport_right - viewport_x);
        const uint32_t viewport_height =
            std::max(1u, viewport_bottom - viewport_y);

        command_buffer->SetViewport(
            static_cast<float>(viewport_x), static_cast<float>(viewport_y),
            static_cast<float>(viewport_width),
            static_cast<float>(viewport_height), 0.0f, 1.0f);
        command_buffer->SetScissor(
            static_cast<int32_t>(viewport_x),
            static_cast<int32_t>(viewport_y),
            viewport_width, viewport_height);
        command_buffer->BindPipeline(
            pipeline->GetNativeHandle(),
            pipeline->GetBindPoint());

        MaterialParameters draw_material = draw_call.material;
        uint32_t instance_count = 1;
        if (draw_call.instance_buffer != INVALID_INSTANCE_BUFFER) {
            const auto instance_buffer =
                buffers_.find(draw_call.instance_buffer);
            if (instance_buffer == buffers_.end()) {
                SPDLOG_WARN("Invalid instance buffer in draw call");
                return;
            }
            const size_t required_size =
                sizeof(InstanceData) * draw_call.instance_count;
            if (!instance_buffer->second.buffer ||
                required_size > instance_buffer->second.buffer->GetSize()) {
                SPDLOG_WARN(
                    "Instance draw requires {} bytes, but the buffer has {}",
                    required_size,
                    instance_buffer->second.buffer ?
                        instance_buffer->second.buffer->GetSize() : 0);
                return;
            }
            instance_count = draw_call.instance_count;
            draw_material.SetBuffer(
                "gInstanceData", draw_call.instance_buffer, 0,
                required_size);
        } else if (draw_call.instance_count > 1) {
            SPDLOG_WARN(
                "Draw call requests {} instances without an instance buffer",
                draw_call.instance_count);
        }

        BindMaterialResources(
            command_buffer, draw_material, pipeline_resource,
            pipeline, true);

        command_buffer->BindVertexBuffer(0, mesh_resource.vertex_buffer.get(), 0);

        void* pipeline_layout = pipeline->GetNativePipelineLayout();

        if (pipeline_resource.layout.push_constant_size > 0) {
            std::vector<uint8_t> push_data(pipeline_resource.layout.push_constant_size, 0);
            FillBuiltinPushConstants(
                push_data, pipeline_resource.layout, draw_call, frame_override);
            ApplyMaterialPushConstants(
                push_data, pipeline_resource.layout, draw_material);

            command_buffer->PushConstants(
                pipeline_layout,
                pipeline_resource.layout.push_constant_stage_flags != 0 ?
                    pipeline_resource.layout.push_constant_stage_flags : (0x1 | 0x2),
                0,
                static_cast<uint32_t>(push_data.size()),
                push_data.data()
            );
        }

        if (mesh_resource.index_count > 0 && mesh_resource.index_buffer) {
            command_buffer->BindIndexBuffer(mesh_resource.index_buffer.get(), 0);
            command_buffer->DrawIndexed(
                mesh_resource.index_count, instance_count, 0, 0, 0);
            if (performance_stats_) {
                const uint64_t triangles =
                    pipeline_resource.topology == Topology::TriangleList ?
                    static_cast<uint64_t>(mesh_resource.index_count / 3) *
                        instance_count : 0;
                performance_stats_->RecordDrawCall(triangles);
            }
        } else {
            command_buffer->Draw(
                mesh_resource.vertex_count, instance_count, 0, 0);
            if (performance_stats_) {
                const uint64_t triangles =
                    pipeline_resource.topology == Topology::TriangleList ?
                    static_cast<uint64_t>(mesh_resource.vertex_count / 3) *
                        instance_count : 0;
                performance_stats_->RecordDrawCall(triangles);
            }
        }
    }

    void Renderer::CreateDefaultVertexLayout(RHIVertexBinding& binding, std::vector<RHIVertexAttribute>& attributes) {
        binding.binding = 0;
        binding.stride = sizeof(Vertex);
        binding.input_rate = InputRate::Vertex;

        attributes.push_back({
            .location = 0,
            .binding = 0,
            .offset = offsetof(Vertex, position),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 1,
            .binding = 0,
            .offset = offsetof(Vertex, color),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 2,
            .binding = 0,
            .offset = offsetof(Vertex, texcoord),
            .format = Format::R32G32_SFLOAT
        });

        attributes.push_back({
            .location = 3,
            .binding = 0,
            .offset = offsetof(Vertex, normal),
            .format = Format::R32G32B32_SFLOAT
        });

        attributes.push_back({
            .location = 4,
            .binding = 0,
            .offset = offsetof(Vertex, tangent),
            .format = Format::R32G32B32A32_SFLOAT
        });

        attributes.push_back({
            .location = 5,
            .binding = 0,
            .offset = offsetof(Vertex, joints),
            .format = Format::R32G32B32A32_UINT
        });

        attributes.push_back({
            .location = 6,
            .binding = 0,
            .offset = offsetof(Vertex, weights),
            .format = Format::R32G32B32A32_SFLOAT
        });
    }

    bool Renderer::ReflectShaderLayout(const std::string& file_path, const std::string& entry_point,
                                       ShaderLayout* out_layout, RHIShaderStage* out_stage) {
        if (!ReflectShaderLayoutWithSlang(file_path, entry_point, out_layout, out_stage)) {
            return false;
        }

        SPDLOG_DEBUG("Shader reflected with Slang: {} (push={} bytes, descriptors={})",
                     file_path,
                     out_layout ? out_layout->push_constant_size : 0,
                     out_layout ? out_layout->descriptor_bindings.size() : 0);
        return true;
    }

    ShaderLayout Renderer::MergeShaderLayouts(const ShaderLayout& vertex_layout, const ShaderLayout& fragment_layout) {
        ShaderLayout merged;
        merged.push_constant_properties = vertex_layout.push_constant_properties;
        merged.push_constant_size = vertex_layout.push_constant_size;
        merged.push_constant_stage_flags = vertex_layout.push_constant_stage_flags;

        std::unordered_set<std::string> property_names;
        for (const auto& property : merged.push_constant_properties) {
            property_names.insert(property.name);
        }
        for (const auto& property : fragment_layout.push_constant_properties) {
            if (property_names.insert(property.name).second) {
                merged.push_constant_properties.push_back(property);
            }
            merged.push_constant_size = std::max(merged.push_constant_size, property.offset + property.size);
        }
        merged.push_constant_size = std::max(merged.push_constant_size, fragment_layout.push_constant_size);
        merged.push_constant_stage_flags |= fragment_layout.push_constant_stage_flags;

        merged.texture_bindings = vertex_layout.texture_bindings;
        std::unordered_set<uint32_t> binding_keys;
        for (const auto& binding : merged.texture_bindings) {
            binding_keys.insert((binding.set << 16) | binding.binding);
        }
        for (const auto& binding : fragment_layout.texture_bindings) {
            uint32_t key = (binding.set << 16) | binding.binding;
            if (binding_keys.insert(key).second) {
                merged.texture_bindings.push_back(binding);
            }
        }

        merged.descriptor_bindings = vertex_layout.descriptor_bindings;
        std::unordered_set<uint32_t> descriptor_keys;
        for (const auto& binding : merged.descriptor_bindings) {
            descriptor_keys.insert((binding.set << 16) | binding.binding);
        }
        for (const auto& binding : fragment_layout.descriptor_bindings) {
            uint32_t key = (binding.set << 16) | binding.binding;
            if (descriptor_keys.insert(key).second) {
                merged.descriptor_bindings.push_back(binding);
            }
        }

        return merged;
    }

    void Renderer::FillBuiltinPushConstants(
        std::vector<uint8_t>& push_data, const ShaderLayout& layout,
        const DrawCall& draw_call, const FrameParams* frame_override) const {
        const FrameParams& frame =
            frame_override ? *frame_override : draw_call.frame;
        const glm::mat4& world_matrix = draw_call.transform.GetWorldMatrix();
        if (const auto* property = FindProperty(layout, "modelMatrix")) {
            CopyBytes(push_data, property->offset, property->size, &world_matrix);
        }
        if (const auto* property = FindProperty(layout, "viewProjMatrix")) {
            CopyBytes(push_data, property->offset, property->size, &frame.view_proj);
        }
        if (const auto* property = FindProperty(layout, "inverseViewProjMatrix")) {
            const glm::mat4 inverse_view_proj = glm::inverse(frame.view_proj);
            CopyBytes(push_data, property->offset, property->size, &inverse_view_proj);
        }
        if (const auto* property = FindProperty(layout, "cameraPos")) {
            const glm::vec3& camera_pos = frame.camera_pos;
            CopyBytes(push_data, property->offset, property->size, &camera_pos);
        }
        if (!current_frame_data_.directional_lights.empty()) {
            const DirectionalLight& light = current_frame_data_.directional_lights.front();
            if (const auto* property = FindProperty(layout, "lightDir")) {
                CopyBytes(push_data, property->offset, property->size, &light.direction);
            }
            if (const auto* property = FindProperty(layout, "lightColor")) {
                CopyBytes(push_data, property->offset, property->size, &light.color);
            }
            if (const auto* property = FindProperty(layout, "lightIntensity")) {
                CopyBytes(push_data, property->offset, property->size, &light.intensity);
            }
        }
        if (const auto* property = FindProperty(layout, "ambientColor")) {
            CopyBytes(push_data, property->offset, property->size, &current_frame_data_.ambient.color);
        }
        if (const auto* property = FindProperty(layout, "iblIntensity")) {
            CopyBytes(push_data, property->offset, property->size, &current_frame_data_.environment.intensity);
        }
        if (const auto* property = FindProperty(layout, "useIBL")) {
            const int32_t use_ibl =
                current_frame_data_.environment.irradiance != INVALID_TEXTURE &&
                current_frame_data_.environment.prefiltered != INVALID_TEXTURE &&
                current_frame_data_.environment.brdf_lut != INVALID_TEXTURE ? 1 : 0;
            CopyBytes(push_data, property->offset, property->size, &use_ibl);
        }
    }

    void Renderer::ApplyMaterialPushConstants(std::vector<uint8_t>& push_data, const ShaderLayout& layout,
                                              const MaterialParameters& material) const {
        for (const auto& property : layout.push_constant_properties) {
            const MaterialValue* value = material.GetValue(property.name);
            if (!value) continue;

            uint32_t copy_size = std::min<uint32_t>(
                property.size, static_cast<uint32_t>(value->data.size()));
            if (copy_size == 0) continue;
            CopyBytes(push_data, property.offset, copy_size, value->data.data());
        }
    }
}
