#include "leisure/render/renderer_impl.h"
#include "leisure/core/performance_stats.h"
#include "leisure/render/deferred_rendering.h"
#include "leisure/render/post_processing.h"
#include "leisure/render/render_graph.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "ui/overlay_draw_data.h"
#include <leisure/core/logger.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <leisure/math/math.h>
#include <limits>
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

        bool IsRendererOwnedTextureBinding(const std::string& name) {
            return name == "gIrradianceMap" ||
                   name == "gPrefilteredMap" ||
                   name == "gBRDFLUT";
        }

        bool IsRendererOwnedPushConstant(const std::string& name) {
            return name == "iblIntensity" ||
                   name == "useIBL" ||
                   name == "time" ||
                   name == "fogColor" ||
                   name == "fogDensity" ||
                   name == "fogStart" ||
                   name == "fogEnd" ||
                   name == "useFog" ||
                   name == "fogEnabled";
        }

        void CopyBytes(std::vector<uint8_t>& data, uint32_t offset, uint32_t size, const void* source) {
            if (!source || offset >= data.size()) return;
            const uint32_t writable = static_cast<uint32_t>(data.size() - offset);
            std::memcpy(data.data() + offset, source, std::min(size, writable));
        }

        template <typename T>
        void CopyPropertyValue(std::vector<uint8_t>& data,
                               const ShaderProperty* property,
                               const T& value) {
            if (!property) return;
            CopyBytes(data, property->offset,
                      std::min<uint32_t>(
                          property->size,
                          static_cast<uint32_t>(sizeof(T))),
                      &value);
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

        constexpr uint32_t kForwardPlusDefaultTileSize = 16;
        constexpr uint32_t kForwardPlusFallbackMaxLights = 128;
        constexpr uint32_t kForwardPlusFallbackMaxLightsPerTile = 64;

        enum class GPULightType : uint32_t {
            Directional = 0,
            Point = 1,
            Spot = 2,
            RectangleArea = 3,
            CircleArea = 4,
        };

        struct alignas(16) GPUForwardPlusFrame {
            UVec4 light_counts = UVec4(0);
            UVec4 tile_info = UVec4(1, 1, kForwardPlusDefaultTileSize,
                                              kForwardPlusFallbackMaxLightsPerTile);
            Vec4 ambient = Vec4(0.0f);
            Vec4 camera_pos_time = Vec4(0.0f);
            Mat4 view = Mat4(1.0f);
            Mat4 projection = Mat4(1.0f);
            Mat4 view_proj = Mat4(1.0f);
            Mat4 inverse_view_proj = Mat4(1.0f);
            Vec4 screen_size = Vec4(1.0f);
        };

        struct alignas(16) GPUForwardLight {
            Vec4 position_range = Vec4(0.0f);
            Vec4 direction_outer_cos = Vec4(0.0f);
            Vec4 color_intensity = Vec4(1.0f);
            Vec4 params = Vec4(0.0f);
            Vec4 extra = Vec4(0.0f);
        };

        struct alignas(16) GPUForwardTile {
            uint32_t offset = 0;
            uint32_t count = 0;
            uint32_t padding0 = 0;
            uint32_t padding1 = 0;
        };

        BoundingSphere ComputeBounds(const MeshData& mesh_data) {
            BoundingSphere bounds;
            if (mesh_data.vertices.empty()) {
                return bounds;
            }
            Vec3 minimum(std::numeric_limits<float>::max());
            Vec3 maximum(std::numeric_limits<float>::lowest());
            for (const Vertex& vertex : mesh_data.vertices) {
                minimum = Min(minimum, vertex.position);
                maximum = Max(maximum, vertex.position);
            }
            bounds.center = (minimum + maximum) * 0.5f;
            for (const Vertex& vertex : mesh_data.vertices) {
                bounds.radius = std::max(
                    bounds.radius, Length(vertex.position - bounds.center));
            }
            return bounds;
        }

        BoundingSphere ComputeBounds(
            const MeshData& mesh_data,
            const MeshSubmeshRange& range) {
            BoundingSphere bounds;
            if (mesh_data.vertices.empty()) {
                return bounds;
            }

            Vec3 minimum(std::numeric_limits<float>::max());
            Vec3 maximum(std::numeric_limits<float>::lowest());
            bool has_vertices = false;

            auto include_vertex = [&](uint32_t vertex_index) {
                if (vertex_index >= mesh_data.vertices.size()) {
                    return;
                }
                const Vec3& position = mesh_data.vertices[vertex_index].position;
                minimum = Min(minimum, position);
                maximum = Max(maximum, position);
                has_vertices = true;
            };

            if (!mesh_data.indices.empty() && range.index_count > 0) {
                const uint32_t first_index =
                    std::min<uint32_t>(
                        range.first_index,
                        static_cast<uint32_t>(mesh_data.indices.size()));
                const uint32_t index_end =
                    std::min<uint32_t>(
                        first_index + range.index_count,
                        static_cast<uint32_t>(mesh_data.indices.size()));
                for (uint32_t index = first_index; index < index_end; ++index) {
                    const int64_t vertex_index =
                        static_cast<int64_t>(mesh_data.indices[index]) +
                        static_cast<int64_t>(range.vertex_offset);
                    if (vertex_index >= 0) {
                        include_vertex(static_cast<uint32_t>(vertex_index));
                    }
                }
            } else {
                const uint32_t first_vertex =
                    std::min<uint32_t>(
                        range.first_vertex,
                        static_cast<uint32_t>(mesh_data.vertices.size()));
                const uint32_t vertex_count = range.vertex_count > 0 ?
                    range.vertex_count :
                    static_cast<uint32_t>(mesh_data.vertices.size()) -
                        first_vertex;
                const uint32_t vertex_end =
                    std::min<uint32_t>(
                        first_vertex + vertex_count,
                        static_cast<uint32_t>(mesh_data.vertices.size()));
                for (uint32_t vertex = first_vertex;
                     vertex < vertex_end; ++vertex) {
                    include_vertex(vertex);
                }
            }

            if (!has_vertices) {
                return bounds;
            }

            bounds.center = (minimum + maximum) * 0.5f;

            auto expand_radius = [&](uint32_t vertex_index) {
                if (vertex_index >= mesh_data.vertices.size()) {
                    return;
                }
                bounds.radius = std::max(
                    bounds.radius,
                    Length(mesh_data.vertices[vertex_index].position -
                           bounds.center));
            };

            if (!mesh_data.indices.empty() && range.index_count > 0) {
                const uint32_t first_index =
                    std::min<uint32_t>(
                        range.first_index,
                        static_cast<uint32_t>(mesh_data.indices.size()));
                const uint32_t index_end =
                    std::min<uint32_t>(
                        first_index + range.index_count,
                        static_cast<uint32_t>(mesh_data.indices.size()));
                for (uint32_t index = first_index; index < index_end; ++index) {
                    const int64_t vertex_index =
                        static_cast<int64_t>(mesh_data.indices[index]) +
                        static_cast<int64_t>(range.vertex_offset);
                    if (vertex_index >= 0) {
                        expand_radius(static_cast<uint32_t>(vertex_index));
                    }
                }
            } else {
                const uint32_t first_vertex =
                    std::min<uint32_t>(
                        range.first_vertex,
                        static_cast<uint32_t>(mesh_data.vertices.size()));
                const uint32_t vertex_count = range.vertex_count > 0 ?
                    range.vertex_count :
                    static_cast<uint32_t>(mesh_data.vertices.size()) -
                        first_vertex;
                const uint32_t vertex_end =
                    std::min<uint32_t>(
                        first_vertex + vertex_count,
                        static_cast<uint32_t>(mesh_data.vertices.size()));
                for (uint32_t vertex = first_vertex;
                     vertex < vertex_end; ++vertex) {
                    expand_radius(vertex);
                }
            }

            return bounds;
        }

        std::array<Vec4, 6> ExtractFrustumPlanes(
            const Mat4& view_projection) {
            const Vec4 row0(
                view_projection[0][0], view_projection[1][0],
                view_projection[2][0], view_projection[3][0]);
            const Vec4 row1(
                view_projection[0][1], view_projection[1][1],
                view_projection[2][1], view_projection[3][1]);
            const Vec4 row2(
                view_projection[0][2], view_projection[1][2],
                view_projection[2][2], view_projection[3][2]);
            const Vec4 row3(
                view_projection[0][3], view_projection[1][3],
                view_projection[2][3], view_projection[3][3]);

            std::array<Vec4, 6> planes = {
                row3 + row0, row3 - row0, row3 + row1,
                row3 - row1, row2, row3 - row2,
            };
            for (Vec4& plane : planes) {
                const float length = Length(Vec3(plane));
                if (length > 0.00001f) {
                    plane /= length;
                }
            }
            return planes;
        }

        BoundingSphere TransformBounds(
            const BoundingSphere& local_bounds,
            const Mat4& transform) {
            BoundingSphere world_bounds;
            world_bounds.center = Vec3(
                transform * Vec4(local_bounds.center, 1.0f));
            const float scale = std::max({
                Length(Vec3(transform[0])),
                Length(Vec3(transform[1])),
                Length(Vec3(transform[2])),
            });
            world_bounds.radius = local_bounds.radius * scale;
            return world_bounds;
        }

        bool SphereIntersectsFrustum(
            const BoundingSphere& bounds,
            const Mat4& view_projection) {
            const auto planes = ExtractFrustumPlanes(view_projection);
            for (const Vec4& plane : planes) {
                const float distance =
                    Dot(Vec3(plane), bounds.center) + plane.w;
                if (distance < -bounds.radius) {
                    return false;
                }
            }
            return true;
        }

        bool MatrixLooksUsable(const Mat4& matrix) {
            return matrix != Mat4(1.0f);
        }

        bool ProjectSphereToTiles(
            const Vec3& center, float radius,
            const FrameParams& frame, uint32_t width, uint32_t height,
            uint32_t tile_size, uint32_t tile_count_x,
            uint32_t tile_count_y, uint32_t* min_tile_x,
            uint32_t* min_tile_y, uint32_t* max_tile_x,
            uint32_t* max_tile_y) {
            if (!min_tile_x || !min_tile_y || !max_tile_x || !max_tile_y ||
                width == 0 || height == 0 || tile_count_x == 0 ||
                tile_count_y == 0 || !MatrixLooksUsable(frame.view_proj)) {
                return false;
            }

            Vec2 min_ndc(std::numeric_limits<float>::max());
            Vec2 max_ndc(std::numeric_limits<float>::lowest());
            bool projected_any = false;
            for (int z = -1; z <= 1; z += 2) {
                for (int y = -1; y <= 1; y += 2) {
                    for (int x = -1; x <= 1; x += 2) {
                        const Vec3 corner =
                            center + Vec3(x, y, z) * radius;
                        const Vec4 clip =
                            frame.view_proj * Vec4(corner, 1.0f);
                        if (std::abs(clip.w) < 0.00001f) {
                            continue;
                        }
                        const Vec3 ndc = Vec3(clip) / clip.w;
                        if (ndc.z < -0.25f || ndc.z > 1.25f) {
                            continue;
                        }
                        min_ndc = Min(min_ndc, Vec2(ndc));
                        max_ndc = Max(max_ndc, Vec2(ndc));
                        projected_any = true;
                    }
                }
            }
            if (!projected_any) {
                const Vec3 view_center =
                    Vec3(frame.view * Vec4(center, 1.0f));
                if (view_center.z + radius >= 0.0f) {
                    *min_tile_x = 0;
                    *min_tile_y = 0;
                    *max_tile_x = tile_count_x - 1;
                    *max_tile_y = tile_count_y - 1;
                    return true;
                }
                return false;
            }

            const float min_x = min_ndc.x * 0.5f + 0.5f;
            const float max_x = max_ndc.x * 0.5f + 0.5f;
            const float min_y = 0.5f - max_ndc.y * 0.5f;
            const float max_y = 0.5f - min_ndc.y * 0.5f;
            if (max_x < 0.0f || min_x > 1.0f ||
                max_y < 0.0f || min_y > 1.0f) {
                return false;
            }

            auto to_tile = [&](float normalized, uint32_t pixel_count,
                               uint32_t tile_count) {
                const float pixels =
                    std::clamp(normalized, 0.0f, 1.0f) *
                    static_cast<float>(pixel_count);
                return static_cast<uint32_t>(
                    std::min(
                        tile_count - 1,
                        static_cast<uint32_t>(
                            pixels / static_cast<float>(tile_size))));
            };
            *min_tile_x = to_tile(min_x, width, tile_count_x);
            *max_tile_x = to_tile(max_x, width, tile_count_x);
            *min_tile_y = to_tile(min_y, height, tile_count_y);
            *max_tile_y = to_tile(max_y, height, tile_count_y);
            return true;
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
                << static_cast<uint32_t>(desc.alpha_blend_op) << '|'
                << desc.vertex_bindings.size() << '|'
                << desc.vertex_attributes.size();
            for (const RHIVertexBinding& binding : desc.vertex_bindings) {
                key << '|' << binding.binding << ':'
                    << binding.stride << ':'
                    << binding.input_rate;
            }
            for (const RHIVertexAttribute& attribute :
                 desc.vertex_attributes) {
                key << '|' << attribute.location << ':'
                    << attribute.binding << ':'
                    << attribute.offset << ':'
                    << attribute.format;
            }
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

        std::unordered_set<std::string> CollectSlangPushConstantNames(
            const std::string& file_path,
            const std::string& entry_point,
            const std::string& source) {
            std::unordered_set<std::string> names;

            Slang::ComPtr<slang::IGlobalSession> global_session;
            if (SLANG_FAILED(slang::createGlobalSession(global_session.writeRef())) ||
                !global_session) {
                return names;
            }

            slang::TargetDesc target_desc{};
            target_desc.format = SLANG_SPIRV;
            target_desc.profile = global_session->findProfile("spirv_1_5");

            const std::filesystem::path shader_path(file_path);
            const std::string search_path = shader_path.parent_path().string();
            const char* search_paths[] = {search_path.c_str()};

            slang::SessionDesc session_desc{};
            session_desc.targets = &target_desc;
            session_desc.targetCount = 1;
            session_desc.searchPaths = search_paths;
            session_desc.searchPathCount = 1;

            Slang::ComPtr<slang::ISession> session;
            if (SLANG_FAILED(global_session->createSession(
                    session_desc, session.writeRef())) || !session) {
                return names;
            }

            Slang::ComPtr<slang::IBlob> diagnostics;
            std::string module_name = shader_path.stem().string();
            std::replace(module_name.begin(), module_name.end(), '.', '_');
            slang::IModule* module = session->loadModuleFromSourceString(
                module_name.c_str(), file_path.c_str(), source.c_str(),
                diagnostics.writeRef());
            if (!module) {
                return names;
            }

            Slang::ComPtr<slang::IEntryPoint> entry;
            if (SLANG_FAILED(module->findEntryPointByName(
                    entry_point.c_str(), entry.writeRef())) || !entry) {
                return names;
            }

            slang::IComponentType* components[] = {module, entry.get()};
            Slang::ComPtr<slang::IComponentType> composite;
            diagnostics.setNull();
            if (SLANG_FAILED(session->createCompositeComponentType(
                    components, 2, composite.writeRef(),
                    diagnostics.writeRef())) || !composite) {
                return names;
            }

            Slang::ComPtr<slang::IComponentType> linked;
            diagnostics.setNull();
            if (SLANG_FAILED(composite->link(
                    linked.writeRef(), diagnostics.writeRef())) || !linked) {
                return names;
            }

            diagnostics.setNull();
            slang::ProgramLayout* program_layout =
                linked->getLayout(0, diagnostics.writeRef());
            if (!program_layout) {
                return names;
            }

            const unsigned parameter_count = program_layout->getParameterCount();
            for (unsigned i = 0; i < parameter_count; ++i) {
                auto* param = program_layout->getParameterByIndex(i);
                if (param && param->getName() &&
                    param->getCategory() ==
                        slang::ParameterCategory::PushConstantBuffer) {
                    names.insert(param->getName());
                }
            }

            return names;
        }

        bool ReflectShaderLayoutWithSlang(const std::string& file_path,
                                          const std::string& entry_point,
                                          RHIBackend backend,
                                          ShaderLayout* out_layout,
                                          RHIShaderStage* out_stage) {
            if (!out_layout || !out_stage) {
                return false;
            }

            std::string source;
            if (!ReadShaderSource(file_path, &source)) {
                LOG_ERROR("Unable to read shader source for Slang reflection: {}", file_path);
                return false;
            }

            Slang::ComPtr<slang::IGlobalSession> global_session;
            if (SLANG_FAILED(slang::createGlobalSession(global_session.writeRef())) || !global_session) {
                LOG_ERROR("Failed to create Slang global session");
                return false;
            }

            slang::TargetDesc target_desc{};
            std::unordered_set<std::string> push_constant_names;
            if (backend == RHIBackend::Metal) {
                target_desc.format = SLANG_METAL;
                push_constant_names =
                    CollectSlangPushConstantNames(
                        file_path, entry_point, source);
            } else {
                target_desc.format = SLANG_SPIRV;
                target_desc.profile =
                    global_session->findProfile("spirv_1_5");
            }

            const std::filesystem::path shader_path(file_path);
            const std::string search_path = shader_path.parent_path().string();
            const char* search_paths[] = {search_path.c_str()};

            slang::SessionDesc session_desc{};
            session_desc.targets = &target_desc;
            session_desc.targetCount = 1;
            session_desc.searchPaths = search_paths;
            session_desc.searchPathCount = 1;

            Slang::ComPtr<slang::ISession> session;
            if (SLANG_FAILED(global_session->createSession(session_desc, session.writeRef())) || !session) {
                LOG_ERROR("Failed to create Slang reflection session for {}", file_path);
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
                    LOG_ERROR("Slang reflection load failed for {}: {}", file_path, BlobText(diagnostics.get()));
                } else {
                    LOG_ERROR("Slang reflection load failed for {}", file_path);
                }
                return false;
            }

            Slang::ComPtr<slang::IEntryPoint> entry;
            if (SLANG_FAILED(module->findEntryPointByName(entry_point.c_str(), entry.writeRef())) || !entry) {
                LOG_ERROR("Entry point '{}' not found in shader {}", entry_point, file_path);
                return false;
            }

            slang::IComponentType* components[] = {module, entry.get()};
            Slang::ComPtr<slang::IComponentType> composite;
            diagnostics.setNull();
            if (SLANG_FAILED(session->createCompositeComponentType(
                    components, 2, composite.writeRef(), diagnostics.writeRef())) || !composite) {
                if (diagnostics) {
                    LOG_ERROR("Failed to compose Slang shader {}: {}", file_path, BlobText(diagnostics.get()));
                }
                return false;
            }

            Slang::ComPtr<slang::IComponentType> linked;
            diagnostics.setNull();
            if (SLANG_FAILED(composite->link(linked.writeRef(), diagnostics.writeRef())) || !linked) {
                if (diagnostics) {
                    LOG_ERROR("Failed to link Slang shader {}: {}", file_path, BlobText(diagnostics.get()));
                }
                return false;
            }

            diagnostics.setNull();
            slang::ProgramLayout* program_layout = linked->getLayout(0, diagnostics.writeRef());
            if (!program_layout) {
                if (diagnostics) {
                    LOG_ERROR("Failed to get Slang reflection layout for {}: {}", file_path, BlobText(diagnostics.get()));
                } else {
                    LOG_ERROR("Failed to get Slang reflection layout for {}", file_path);
                }
                return false;
            }

            auto* entry_layout = program_layout->findEntryPointByName(entry_point.c_str());
            if (!entry_layout) {
                LOG_ERROR("Slang reflection layout missing entry point '{}' in {}", entry_point, file_path);
                return false;
            }

            RHIShaderStage stage = RHIShaderStage::Vertex;
            if (!ToRHIShaderStage(entry_layout->getStage(), &stage)) {
                LOG_ERROR("Unsupported shader stage {} in {}", static_cast<uint32_t>(entry_layout->getStage()), file_path);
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
                const bool is_push_constant =
                    category == slang::ParameterCategory::PushConstantBuffer ||
                    (category == slang::ParameterCategory::ConstantBuffer &&
                     push_constant_names.find(param->getName()) !=
                         push_constant_names.end());
                if (is_push_constant) {
                    const uint32_t binding = param->getBindingIndex();
                    if (stage == RHIShaderStage::Vertex) {
                        layout.vertex_push_constant_binding = binding;
                    } else if (stage == RHIShaderStage::Fragment) {
                        layout.fragment_push_constant_binding = binding;
                    } else if (stage == RHIShaderStage::Compute) {
                        layout.compute_push_constant_binding = binding;
                    }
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
        LOG_INFO("Renderer constructed");
    }

    Renderer::~Renderer() {
        LOG_INFO("Renderer destroyed");
    }

    bool Renderer::Initialize(IRHIDevice* device, IRHISwapchain* swapchain) {
        if (!device || !swapchain) {
            LOG_ERROR("Invalid device or swapchain for renderer initialization");
            return false;
        }

        device_ = device;
        swapchain_ = swapchain;

        // Transient per-frame descriptor sets are allocated per draw and freed
        // when the frame slot fence completes. Multi-pass scenes need enough
        // headroom for scene, shadow, post, and UI draws in the same slot.
        constexpr uint32_t kTransientDescriptorSetPoolSize = 4096;
        descriptor_pool_ = CreateRHIDescriptorPool(
            device_,
            kTransientDescriptorSetPoolSize,
            {RHIDescriptorType::CombinedImageSampler,
             RHIDescriptorType::UniformBuffer,
             RHIDescriptorType::StorageBuffer}
        );
        if (!descriptor_pool_) {
            LOG_ERROR("Failed to create descriptor pool");
            return false;
        }

        // Initialize default vertex layout
        CreateDefaultVertexLayout(default_vertex_binding_, default_vertex_attributes_);
        default_layout_initialized_ = true;

        const Mat4 identity_joint(1.0f);
        default_skinning_buffer_ = CreateBuffer(
            sizeof(identity_joint), RHIBufferUsage::Storage, &identity_joint);
        if (default_skinning_buffer_ == INVALID_BUFFER) {
            LOG_ERROR("Failed to create default skinning buffer");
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
            LOG_ERROR("Failed to create fallback texture resources");
            return false;
        }

        LOG_INFO("Renderer initialized successfully");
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
        forward_plus_frame_buffer_ = INVALID_BUFFER;
        forward_plus_lights_buffer_ = INVALID_BUFFER;
        forward_plus_tiles_buffer_ = INVALID_BUFFER;
        forward_plus_indices_buffer_ = INVALID_BUFFER;
        forward_plus_frame_capacity_ = 0;
        forward_plus_lights_capacity_ = 0;
        forward_plus_tiles_capacity_ = 0;
        forward_plus_indices_capacity_ = 0;
        pending_draws_.clear();
        frame_descriptor_sets_.clear();

        device_ = nullptr;
        swapchain_ = nullptr;
        default_layout_initialized_ = false;

        LOG_DEBUG("Renderer resources cleaned up");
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
            LOG_ERROR("Renderer not initialized");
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
            LOG_ERROR("Failed to reflect shader with Slang: {}", file_path);
            return INVALID_SHADER;
        }

        auto shader = CreateRHIShader(device_, spv_path, stage);
        if (!shader) {
            LOG_ERROR("Failed to load shader: {}", spv_path);
            return INVALID_SHADER;
        }

        ShaderHandle handle = next_shader_id_++;
        shaders_[handle] = ShaderResource{
            .shader = std::move(shader),
            .source_path = file_path,
            .entry_point = entry_point,
            .layout = std::move(layout)
        };

        LOG_DEBUG("Shader loaded: {} (handle={})", file_path, handle);
        return handle;
    }

    void Renderer::DestroyShader(ShaderHandle shader) {
        auto it = shaders_.find(shader);
        if (it != shaders_.end()) {
            it->second.shader.reset();
            shaders_.erase(it);
            LOG_DEBUG("Shader destroyed: handle={}", shader);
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
            LOG_ERROR("Failed to create vertex buffer");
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

        const BoundingSphere bounds = ComputeBounds(mesh_data);
        MeshHandle handle = next_mesh_id_++;
        meshes_[handle] = MeshResource{
            .vertex_buffer = std::move(vertex_buffer),
            .index_buffer = std::move(index_buffer),
            .vertex_count = static_cast<uint32_t>(mesh_data.vertices.size()),
            .index_count = index_count,
            .bounds = bounds,
            .submeshes = BuildSubmeshRanges(mesh_data, bounds),
        };

        LOG_DEBUG("Mesh created: {} vertices, {} indices, {} submeshes (handle={})",
                  mesh_data.vertices.size(), index_count,
                  meshes_[handle].submeshes.size(), handle);
        return handle;
    }

    void Renderer::DestroyMesh(MeshHandle mesh) {
        auto it = meshes_.find(mesh);
        if (it != meshes_.end()) {
            it->second.vertex_buffer.reset();
            it->second.index_buffer.reset();
            meshes_.erase(it);
            LOG_DEBUG("Mesh destroyed: handle={}", mesh);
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
        if (!pipeline_desc.vertex_bindings.empty() ||
            !pipeline_desc.vertex_attributes.empty()) {
            desc.vertex_bindings = pipeline_desc.vertex_bindings;
            desc.vertex_attributes = pipeline_desc.vertex_attributes;
        } else {
            desc.vertex_bindings.push_back(default_vertex_binding_);
            desc.vertex_attributes = default_vertex_attributes_;
        }
        desc.topology = pipeline_desc.topology;
        desc.polygon_mode = pipeline_desc.polygon_mode;
        desc.cull_mode = pipeline_desc.cull_mode;
        desc.front_face = pipeline_desc.front_face;
        desc.color_write_mask = pipeline_desc.color_write_mask;
        desc.dynamic_states = pipeline_desc.dynamic_states;
        desc.push_constant_size = pipeline_layout.push_constant_size;
        desc.push_constant_stage_flags =
            pipeline_layout.push_constant_stage_flags;
        desc.vertex_push_constant_binding =
            pipeline_layout.vertex_push_constant_binding;
        desc.fragment_push_constant_binding =
            pipeline_layout.fragment_push_constant_binding;
        desc.compute_push_constant_binding =
            pipeline_layout.compute_push_constant_binding;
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
            LOG_ERROR("Invalid shader handles for pipeline creation");
            return INVALID_PIPELINE;
        }

        if (!vs_it->second.shader ||
            (pipeline_desc.fragment_shader != INVALID_SHADER &&
             !fs_it->second.shader)) {
            LOG_ERROR("Invalid shaders for pipeline creation");
            return INVALID_PIPELINE;
        }

        ShaderLayout pipeline_layout = pipeline_desc.fragment_shader != INVALID_SHADER ?
            MergeShaderLayouts(vs_it->second.layout, fs_it->second.layout) :
            vs_it->second.layout;
        auto pipeline =
            CreateGraphicsRHIPipeline(pipeline_desc, pipeline_layout);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            LOG_ERROR("Failed to create graphics pipeline");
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

        LOG_DEBUG("Pipeline created (handle={})", handle);
        return handle;
    }

    IRHIPipeline* Renderer::ResolveGraphicsPipeline(
        PipelineResource* resource, RHITextureFormat color_format,
        uint32_t color_attachment_count, bool has_depth) {
        if (!resource || resource->compute_shader != INVALID_SHADER) {
            return nullptr;
        }
        GraphicsPipelineDesc desc = resource->graphics_desc;
        desc.color_attachment_format = ToRenderFormat(color_format);
        desc.color_attachment_count = color_attachment_count;
        if (!has_depth) {
            desc.depth_attachment_format = 0;
            desc.depth_test_enable = false;
            desc.depth_write_enable = false;
        }
        if (desc.color_attachment_format ==
                resource->graphics_desc.color_attachment_format &&
            desc.color_attachment_count ==
                resource->graphics_desc.color_attachment_count &&
            desc.depth_attachment_format ==
                resource->graphics_desc.depth_attachment_format) {
            return resource->pipeline.get();
        }
        const uint64_t key =
            (static_cast<uint64_t>(desc.color_attachment_format) << 32) |
            (static_cast<uint64_t>(desc.color_attachment_count) << 24) |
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
            LOG_ERROR("Invalid compute shader handle");
            return INVALID_PIPELINE;
        }

        RHIPipelineDesc desc;
        desc.compute_shader = shader_it->second.shader.get();
        desc.push_constant_size = shader_it->second.layout.push_constant_size;
        desc.push_constant_stage_flags =
            shader_it->second.layout.push_constant_stage_flags;
        desc.vertex_push_constant_binding =
            shader_it->second.layout.vertex_push_constant_binding;
        desc.fragment_push_constant_binding =
            shader_it->second.layout.fragment_push_constant_binding;
        desc.compute_push_constant_binding =
            shader_it->second.layout.compute_push_constant_binding;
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
            LOG_ERROR("Failed to create compute pipeline");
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
        LOG_DEBUG("Compute pipeline created (handle={})", handle);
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
            LOG_DEBUG("Pipeline destroyed: handle={}", pipeline);
        }
    }

    TextureHandle Renderer::RegisterTexture(IRHITexture* texture, IRHISampler* sampler) {
        if (!texture || !sampler) {
            LOG_ERROR("Invalid texture or sampler for registration");
            return INVALID_TEXTURE;
        }

        TextureHandle handle = next_texture_id_++;
        textures_[handle] = TextureResource{
            .rhi_texture = texture,
            .rhi_sampler = sampler
        };

        LOG_DEBUG("Texture registered (handle={})", handle);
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

    bool Renderer::GetTextureBinding(
        TextureHandle texture, TextureBindingInfo* binding) const {
        if (!binding) {
            return false;
        }
        const auto it = textures_.find(texture);
        if (it == textures_.end() || !it->second.rhi_texture ||
            !it->second.rhi_sampler) {
            return false;
        }

        binding->texture = it->second.rhi_texture;
        binding->sampler = it->second.rhi_sampler;
        binding->render_texture = it->second.render_texture;
        binding->depth =
            it->second.rhi_texture->GetFormat() ==
            RHITextureFormat::D32_SFLOAT;
        return true;
    }

    void Renderer::DestroyTexture(TextureHandle texture) {
        auto it = textures_.find(texture);
        if (it != textures_.end()) {
            textures_.erase(it);
            LOG_DEBUG("Texture destroyed: handle={}", texture);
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

    IRHIBuffer* Renderer::ResolveBuffer(BufferHandle buffer) const {
        const auto it = buffers_.find(buffer);
        return it != buffers_.end() ? it->second.buffer.get() : nullptr;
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

    bool Renderer::BindMaterialResources(
        IRHICommandBuffer* command_buffer,
        const MaterialParameters& material,
        const PipelineResource& pipeline_resource,
        IRHIPipeline* pipeline,
        bool use_environment_fallback) {
        if (!pipeline) {
            return false;
        }
        void* pipeline_layout = pipeline->GetNativePipelineLayout();
        if (!pipeline_layout) return false;
        if (pipeline_resource.layout.descriptor_bindings.empty()) return true;

        std::unordered_map<uint32_t, void*> descriptor_sets_by_set;
        std::unordered_set<uint32_t> bound_sets;

        auto resolve_texture = [&](const std::string& name) {
            if (use_environment_fallback && IsRendererOwnedTextureBinding(name)) {
                if (name == "gIrradianceMap") {
                    return current_frame_data_.environment.irradiance;
                }
                if (name == "gPrefilteredMap") {
                    return current_frame_data_.environment.prefiltered;
                }
                if (name == "gBRDFLUT") {
                    return current_frame_data_.environment.brdf_lut;
                }
            }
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
                if (!texture || !sampler) return false;
                descriptor_set = allocate_set(binding.set);
                if (!descriptor_set) return false;
                descriptor_pool_->WriteImageSampler(
                    descriptor_set, binding.binding, texture, sampler);
            } else {
                auto material_buffer = material.GetBuffers().find(binding.name);
                MaterialBufferBinding buffer_binding;
                if (material_buffer != material.GetBuffers().end()) {
                    buffer_binding = material_buffer->second;
                } else if (binding.name == "gJointMatrices") {
                    buffer_binding.buffer = default_skinning_buffer_;
                    buffer_binding.range = sizeof(Mat4);
                } else if (binding.name == "gForwardPlusFrame") {
                    buffer_binding.buffer = forward_plus_frame_buffer_;
                    buffer_binding.range = sizeof(GPUForwardPlusFrame);
                } else if (binding.name == "gForwardPlusLights") {
                    buffer_binding.buffer = forward_plus_lights_buffer_;
                    buffer_binding.range = forward_plus_lights_capacity_;
                } else if (binding.name == "gForwardPlusTiles") {
                    buffer_binding.buffer = forward_plus_tiles_buffer_;
                    buffer_binding.range = forward_plus_tiles_capacity_;
                } else if (binding.name == "gForwardPlusLightIndices") {
                    buffer_binding.buffer = forward_plus_indices_buffer_;
                    buffer_binding.range = forward_plus_indices_capacity_;
                } else {
                    LOG_ERROR(
                        "Missing required buffer descriptor '{}'",
                        binding.name);
                    return false;
                }
                auto buffer_it = buffers_.find(buffer_binding.buffer);
                if (buffer_it == buffers_.end() || !buffer_it->second.buffer) {
                    LOG_ERROR(
                        "Invalid buffer for descriptor '{}'",
                        binding.name);
                    return false;
                }
                descriptor_set = allocate_set(binding.set);
                if (!descriptor_set) return false;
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
        return true;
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
        if (!BindMaterialResources(
                command_buffer, parameters, resource,
                resource.pipeline.get(), false)) {
            return false;
        }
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
        const MaterialParameters& pass_parameters,
        bool use_draw_pipelines) {
        if (!command_buffer || !depth_texture ||
            pipelines_.find(pipeline) == pipelines_.end() ||
            !command_buffer->BeginDepthRendering(
                depth_texture, layer, width, height, 1.0f)) {
            return false;
        }
        for (const DrawCall& source : draws) {
            DrawCall draw = source;
            draw.pipeline =
                use_draw_pipelines && source.pipeline != INVALID_PIPELINE ?
                    source.pipeline : pipeline;
            draw.material.MergeFrom(pass_parameters);
            ExecuteDrawCall(
                command_buffer, draw, width, height, RenderViewport{}, nullptr,
                RHITextureFormat::B8G8R8A8_SRGB, 0, true);
        }
        return command_buffer->EndDepthRendering(depth_texture, layer);
    }

    void Renderer::SubmitFrameData(const RenderFrameData& frame_data) {
        current_frame_data_ = frame_data;
        pending_draws_ = frame_data.draws;
        UpdateForwardPlusBuffers();
    }

    void Renderer::SubmitDraw(const DrawCall& draw_call) {
        pending_draws_.push_back(draw_call);
    }

    void Renderer::UpdateForwardPlusBuffers() {
        if (!device_) {
            return;
        }

        const uint32_t render_width = std::max(1u, GetRenderWidth());
        const uint32_t render_height = std::max(1u, GetRenderHeight());
        const uint32_t tile_size = std::max(
            1u, current_frame_data_.forward_plus.tile_size == 0 ?
                kForwardPlusDefaultTileSize :
                current_frame_data_.forward_plus.tile_size);
        const uint32_t tile_count_x =
            std::max(1u, (render_width + tile_size - 1) / tile_size);
        const uint32_t tile_count_y =
            std::max(1u, (render_height + tile_size - 1) / tile_size);
        const uint32_t tile_count = tile_count_x * tile_count_y;
        const uint32_t max_lights = std::max(
            1u, current_frame_data_.forward_plus.max_lights == 0 ?
                kForwardPlusFallbackMaxLights :
                current_frame_data_.forward_plus.max_lights);
        const uint32_t max_lights_per_tile = std::max(
            1u, current_frame_data_.forward_plus.max_lights_per_tile == 0 ?
                kForwardPlusFallbackMaxLightsPerTile :
                current_frame_data_.forward_plus.max_lights_per_tile);

        std::vector<GPUForwardLight> lights;
        lights.reserve(max_lights);
        auto push_light = [&](const GPUForwardLight& light) {
            if (lights.size() < max_lights) {
                lights.push_back(light);
            }
        };

        for (const DirectionalLight& source :
             current_frame_data_.directional_lights) {
            GPUForwardLight light;
            light.position_range = Vec4(0.0f);
            light.direction_outer_cos =
                Vec4(Normalize(source.direction), 0.0f);
            light.color_intensity =
                Vec4(source.color, source.intensity);
            light.params = Vec4(
                static_cast<float>(GPULightType::Directional),
                -1.0f, 0.0f, 0.0f);
            light.extra = Vec4(0.0f);
            push_light(light);
        }

        int32_t shadow_layer = 0;
        for (const PointLight& source : current_frame_data_.point_lights) {
            GPUForwardLight light;
            light.position_range =
                Vec4(source.position, std::max(0.01f, source.range));
            light.direction_outer_cos = Vec4(0.0f);
            light.color_intensity =
                Vec4(source.color, source.intensity);
            const float first_shadow_layer =
                source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
            light.params = Vec4(
                static_cast<float>(GPULightType::Point),
                first_shadow_layer, source.shadow_bias, 0.0f);
            light.extra = Vec4(0.0f);
            push_light(light);
            if (source.casts_shadow) shadow_layer += 6;
        }
        for (const SpotLight& source : current_frame_data_.spot_lights) {
            GPUForwardLight light;
            light.position_range =
                Vec4(source.position, std::max(0.01f, source.range));
            light.direction_outer_cos = Vec4(
                Normalize(source.direction),
                std::cos(source.outer_cone_angle));
            light.color_intensity =
                Vec4(source.color, source.intensity);
            const float first_shadow_layer =
                source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
            light.params = Vec4(
                static_cast<float>(GPULightType::Spot),
                std::cos(source.inner_cone_angle),
                first_shadow_layer, source.shadow_bias);
            light.extra = Vec4(0.0f);
            push_light(light);
            if (source.casts_shadow) ++shadow_layer;
        }
        for (const AreaLight& source : current_frame_data_.area_lights) {
            GPUForwardLight light;
            light.position_range =
                Vec4(source.position, std::max(0.01f, source.range));
            light.direction_outer_cos =
                Vec4(Normalize(source.direction), 0.0f);
            light.color_intensity =
                Vec4(source.color, source.intensity);
            const float first_shadow_layer =
                source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
            const GPULightType type =
                source.shape == AreaLightShape::Circle ?
                    GPULightType::CircleArea : GPULightType::RectangleArea;
            light.params = Vec4(
                static_cast<float>(type), source.width, source.height,
                first_shadow_layer);
            light.extra = Vec4(source.up, source.shadow_bias);
            push_light(light);
            if (source.casts_shadow) ++shadow_layer;
        }
        if (lights.empty()) {
            GPUForwardLight empty_light;
            empty_light.color_intensity = Vec4(0.0f);
            lights.push_back(empty_light);
        }

        std::vector<GPUForwardTile> tiles(tile_count);
        std::vector<uint32_t> indices(
            static_cast<size_t>(tile_count) * max_lights_per_tile, 0);
        const FrameParams& frame = current_frame_data_.frame;
        struct LightTileBounds {
            bool visible = false;
            bool full_screen = false;
            uint32_t min_x = 0;
            uint32_t min_y = 0;
            uint32_t max_x = 0;
            uint32_t max_y = 0;
        };
        std::vector<LightTileBounds> light_bounds(lights.size());
        const bool can_project =
            current_frame_data_.forward_plus.enabled &&
            MatrixLooksUsable(frame.view) &&
            MatrixLooksUsable(frame.projection) &&
            MatrixLooksUsable(frame.view_proj);
        for (uint32_t light_index = 0;
             light_index < static_cast<uint32_t>(lights.size());
             ++light_index) {
            const GPUForwardLight& light = lights[light_index];
            LightTileBounds& bounds = light_bounds[light_index];
            const uint32_t type = static_cast<uint32_t>(light.params.x);
            if (type == static_cast<uint32_t>(GPULightType::Directional) ||
                !can_project) {
                bounds.visible = true;
                bounds.full_screen = true;
                bounds.max_x = tile_count_x - 1;
                bounds.max_y = tile_count_y - 1;
                continue;
            }
            bounds.visible = ProjectSphereToTiles(
                Vec3(light.position_range),
                light.position_range.w, frame,
                render_width, render_height, tile_size,
                tile_count_x, tile_count_y,
                &bounds.min_x, &bounds.min_y,
                &bounds.max_x, &bounds.max_y);
        }
        for (uint32_t tile_y = 0; tile_y < tile_count_y; ++tile_y) {
            for (uint32_t tile_x = 0; tile_x < tile_count_x; ++tile_x) {
                const uint32_t tile_index = tile_y * tile_count_x + tile_x;
                GPUForwardTile& tile = tiles[tile_index];
                tile.offset = tile_index * max_lights_per_tile;
                tile.count = 0;
                for (uint32_t light_index = 0;
                     light_index < static_cast<uint32_t>(lights.size());
                     ++light_index) {
                    const LightTileBounds& bounds = light_bounds[light_index];
                    const bool affects_tile =
                        bounds.visible &&
                        (bounds.full_screen ||
                         (tile_x >= bounds.min_x && tile_x <= bounds.max_x &&
                          tile_y >= bounds.min_y && tile_y <= bounds.max_y));
                    if (!affects_tile ||
                        tile.count >= max_lights_per_tile) {
                        continue;
                    }
                    indices[tile.offset + tile.count] = light_index;
                    ++tile.count;
                }
            }
        }

        GPUForwardPlusFrame gpu_frame;
        gpu_frame.light_counts = UVec4(
            static_cast<uint32_t>(lights.size()),
            static_cast<uint32_t>(current_frame_data_.point_lights.size()),
            static_cast<uint32_t>(current_frame_data_.spot_lights.size()),
            static_cast<uint32_t>(current_frame_data_.area_lights.size()));
        gpu_frame.tile_info = UVec4(
            tile_count_x, tile_count_y, tile_size, max_lights_per_tile);
        gpu_frame.ambient = Vec4(
            current_frame_data_.ambient.color,
            current_frame_data_.ambient.intensity);
        gpu_frame.camera_pos_time = Vec4(
            current_frame_data_.frame.camera_pos,
            current_frame_data_.frame.time);
        gpu_frame.view = current_frame_data_.frame.view;
        gpu_frame.projection = current_frame_data_.frame.projection;
        gpu_frame.view_proj = current_frame_data_.frame.view_proj;
        gpu_frame.inverse_view_proj =
            Inverse(current_frame_data_.frame.view_proj);
        gpu_frame.screen_size = Vec4(
            static_cast<float>(render_width),
            static_cast<float>(render_height),
            1.0f / static_cast<float>(render_width),
            1.0f / static_cast<float>(render_height));

        auto ensure_buffer = [&](BufferHandle* handle, size_t* capacity,
                                 size_t size, RHIBufferUsage usage,
                                 const void* data) {
            if (*handle == INVALID_BUFFER || *capacity < size) {
                if (*handle != INVALID_BUFFER) {
                    DestroyBuffer(*handle);
                }
                *handle = CreateBuffer(size, usage, data);
                *capacity = *handle == INVALID_BUFFER ? 0 : size;
            } else {
                UpdateBuffer(*handle, data, size);
            }
        };

        ensure_buffer(
            &forward_plus_frame_buffer_, &forward_plus_frame_capacity_,
            sizeof(gpu_frame), RHIBufferUsage::Uniform, &gpu_frame);
        const size_t lights_size = sizeof(GPUForwardLight) * lights.size();
        ensure_buffer(
            &forward_plus_lights_buffer_, &forward_plus_lights_capacity_,
            lights_size, RHIBufferUsage::Storage, lights.data());
        const size_t tiles_size = sizeof(GPUForwardTile) * tiles.size();
        ensure_buffer(
            &forward_plus_tiles_buffer_, &forward_plus_tiles_capacity_,
            tiles_size, RHIBufferUsage::Storage, tiles.data());
        const size_t indices_size = sizeof(uint32_t) * indices.size();
        ensure_buffer(
            &forward_plus_indices_buffer_, &forward_plus_indices_capacity_,
            indices_size, RHIBufferUsage::Storage, indices.data());
    }

    bool Renderer::BeginColorPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        TextureHandle color_target, TextureHandle depth_target,
        const Vec4& clear_color, uint32_t* width, uint32_t* height) {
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
            LOG_ERROR("Render texture color/depth sizes do not match");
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

    bool Renderer::BeginBackbufferLoadPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        uint32_t* width, uint32_t* height) {
        if (!command_buffer || !swapchain_ || !width || !height) {
            return false;
        }
        *width = swapchain_->GetWidth();
        *height = swapchain_->GetHeight();
        command_buffer->SetDepthAttachment(nullptr, nullptr);
        return command_buffer->BeginRendering(
            swapchain_->GetNativeImageView(image_index),
            swapchain_->GetNativeImage(image_index),
            *width, *height, nullptr);
    }

    bool Renderer::EndBackbufferPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index) {
        return command_buffer && swapchain_ &&
            command_buffer->EndRendering(
                swapchain_->GetNativeImage(image_index));
    }

    bool Renderer::BeginColorPassMRT(
        IRHICommandBuffer* command_buffer,
        const std::vector<TextureHandle>& color_targets,
        TextureHandle depth_target, const Vec4& clear_color,
        uint32_t* width, uint32_t* height) {
        if (!command_buffer || !width || !height ||
            color_targets.empty()) {
            return false;
        }
        std::vector<IRHITexture*> colors;
        colors.reserve(color_targets.size());
        for (TextureHandle target : color_targets) {
            if (target == BACKBUFFER_TEXTURE || target == INVALID_TEXTURE) {
                return false;
            }
            IRHITexture* texture = ResolveTexture(target);
            if (!texture) {
                return false;
            }
            colors.push_back(texture);
        }
        IRHITexture* depth = depth_target == INVALID_TEXTURE ?
            nullptr : ResolveTexture(depth_target);
        if (depth_target != INVALID_TEXTURE && !depth) {
            return false;
        }
        *width = colors.front()->GetWidth();
        *height = colors.front()->GetHeight();
        for (IRHITexture* color : colors) {
            if (color->GetWidth() != *width ||
                color->GetHeight() != *height) {
                LOG_ERROR("MRT color target sizes do not match");
                return false;
            }
        }
        if (depth &&
            (depth->GetWidth() != *width || depth->GetHeight() != *height)) {
            LOG_ERROR("MRT color/depth target sizes do not match");
            return false;
        }
        const float clear[4] = {
            clear_color.r, clear_color.g, clear_color.b, clear_color.a,
        };
        return command_buffer->BeginTextureRendering(
            colors, depth, *width, *height, clear);
    }

    bool Renderer::EndColorPassMRT(
        IRHICommandBuffer* command_buffer,
        const std::vector<TextureHandle>& color_targets,
        TextureHandle depth_target) {
        std::vector<IRHITexture*> colors;
        colors.reserve(color_targets.size());
        for (TextureHandle target : color_targets) {
            colors.push_back(ResolveTexture(target));
        }
        return command_buffer->EndTextureRendering(
            colors, depth_target == INVALID_TEXTURE ?
                nullptr : ResolveTexture(depth_target));
    }

    bool Renderer::IsDrawVisible(
        const DrawCall& draw, const MeshResource& mesh,
        const FrameParams& frame) const {
        if (!draw.frustum_culling || !MatrixLooksUsable(frame.view_proj)) {
            return true;
        }
        const BoundingSphere& local_bounds =
            ResolveDrawRange(mesh, draw.submesh_index).bounds;
        const BoundingSphere world_bounds =
            TransformBounds(local_bounds, draw.transform.GetWorldMatrix());
        return SphereIntersectsFrustum(world_bounds, frame.view_proj);
    }

    std::vector<Renderer::MeshResource::SubmeshRange>
    Renderer::BuildSubmeshRanges(
        const MeshData& mesh_data,
        const BoundingSphere& full_bounds) const {
        std::vector<MeshSubmeshRange> source_ranges = mesh_data.submeshes;
        if (source_ranges.empty()) {
            MeshSubmeshRange range;
            range.first_index = 0;
            range.index_count =
                static_cast<uint32_t>(mesh_data.indices.size());
            range.first_vertex = 0;
            range.vertex_count =
                static_cast<uint32_t>(mesh_data.vertices.size());
            range.vertex_offset = 0;
            source_ranges.push_back(range);
        }

        std::vector<MeshResource::SubmeshRange> ranges;
        ranges.reserve(source_ranges.size());
        for (const MeshSubmeshRange& source : source_ranges) {
            MeshResource::SubmeshRange range;
            range.first_index = source.first_index;
            range.index_count = source.index_count;
            range.first_vertex = source.first_vertex;
            range.vertex_count = source.vertex_count;
            range.vertex_offset = source.vertex_offset;
            range.bounds = ComputeBounds(mesh_data, source);
            if (range.bounds.radius <= 0.0f) {
                range.bounds = full_bounds;
            }
            ranges.push_back(range);
        }
        return ranges;
    }

    const Renderer::MeshResource::SubmeshRange& Renderer::ResolveDrawRange(
        const MeshResource& mesh, uint32_t submesh_index) const {
        if (!mesh.submeshes.empty() && submesh_index < mesh.submeshes.size()) {
            return mesh.submeshes[submesh_index];
        }
        static const MeshResource::SubmeshRange kEmptyRange;
        return mesh.submeshes.empty() ? kEmptyRange : mesh.submeshes.front();
    }

    bool Renderer::RenderScenePassInternal(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const std::vector<TextureHandle>& color_targets,
        TextureHandle depth_target, LayerMask layer_mask,
        const FrameParams* frame_override,
        const RenderView* render_view_override,
        const Vec4& clear_color, bool render_overlay,
        bool frustum_culling) {
        if (color_targets.empty()) {
            return false;
        }
        uint32_t width = 0;
        uint32_t height = 0;
        const bool backbuffer = color_targets.size() == 1 &&
            color_targets.front() == BACKBUFFER_TEXTURE;
        const bool began = backbuffer ?
            BeginColorPass(
                command_buffer, image_index, color_targets.front(),
                depth_target, clear_color, &width, &height) :
            BeginColorPassMRT(
                command_buffer, color_targets, depth_target,
                clear_color, &width, &height);
        if (!began) {
            return false;
        }
        const RHITextureFormat color_format =
            ResolveTargetFormat(color_targets.front());
        const uint32_t color_attachment_count =
            static_cast<uint32_t>(color_targets.size());
        const bool has_depth = depth_target != INVALID_TEXTURE;

        auto render_view = [&](const RenderViewport& viewport,
                               LayerMask view_layer_mask,
                               const FrameParams* view_frame) {
            std::vector<const DrawCall*> visible_draws;
            visible_draws.reserve(pending_draws_.size());
            for (const DrawCall& draw : pending_draws_) {
                if ((draw.layer_mask & view_layer_mask & layer_mask) == 0) {
                    continue;
                }
                auto mesh_it = meshes_.find(draw.mesh);
                if (mesh_it == meshes_.end()) {
                    continue;
                }
                const FrameParams& culling_frame =
                    view_frame ? *view_frame : draw.frame;
                if (!frustum_culling ||
                    !current_frame_data_.frustum_culling_enabled ||
                    IsDrawVisible(draw, mesh_it->second, culling_frame)) {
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
                    const Vec3& lhs_camera = view_frame ?
                        view_frame->camera_pos : lhs->frame.camera_pos;
                    const Vec3& rhs_camera = view_frame ?
                        view_frame->camera_pos : rhs->frame.camera_pos;
                    const Vec3 lhs_delta =
                        lhs->transform.GetWorldPosition() - lhs_camera;
                    const Vec3 rhs_delta =
                        rhs->transform.GetWorldPosition() - rhs_camera;
                    return Dot(lhs_delta, lhs_delta) >
                        Dot(rhs_delta, rhs_delta);
                });

            for (const DrawCall* draw : visible_draws) {
                ExecuteDrawCall(
                    command_buffer, *draw, width, height, viewport,
                    view_frame, color_format, color_attachment_count,
                    has_depth);
            }
        };

        if (render_view_override) {
            render_view(
                render_view_override->viewport,
                render_view_override->layer_mask,
                &render_view_override->frame);
        } else if (frame_override) {
            render_view(RenderViewport{}, layer_mask, frame_override);
        } else if (current_frame_data_.views.empty()) {
            render_view(RenderViewport{}, layer_mask, nullptr);
        } else {
            for (const RenderView& view : current_frame_data_.views) {
                render_view(
                    view.viewport, view.layer_mask, &view.frame);
            }
        }

        if (render_overlay && overlay_callback_) {
            overlay_callback_(command_buffer);
        }
        return backbuffer ?
            EndColorPass(
                command_buffer, image_index, color_targets.front(),
                depth_target) :
            EndColorPassMRT(command_buffer, color_targets, depth_target);
    }

    bool Renderer::RenderScenePass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const SceneRenderPassDesc& desc) {
        return RenderScenePassInternal(
            command_buffer, image_index, {desc.color_target},
            desc.depth_target, desc.layer_mask, desc.frame_override,
            desc.use_render_view_override ? &desc.render_view_override : nullptr,
            desc.clear_color, desc.render_overlay, desc.frustum_culling);
    }

    bool Renderer::RenderScenePassMRT(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const MRTSceneRenderPassDesc& desc) {
        return RenderScenePassInternal(
            command_buffer, image_index, desc.color_targets,
            desc.depth_target, desc.layer_mask, desc.frame_override,
            desc.use_render_view_override ? &desc.render_view_override : nullptr,
            desc.clear_color, false, desc.frustum_culling);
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
            &resource, ResolveTargetFormat(desc.color_target), 1, false);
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
        if (!BindMaterialResources(
                command_buffer, desc.material, resource, pipeline, false)) {
            EndColorPass(
                command_buffer, image_index,
                desc.color_target, INVALID_TEXTURE);
            return false;
        }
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
            performance_stats_->RecordDrawCall(
                1, PerformanceDrawCategory::Other);
        }
        if (desc.render_overlay && overlay_callback_) {
            overlay_callback_(command_buffer);
        }
        return EndColorPass(
            command_buffer, image_index,
            desc.color_target, INVALID_TEXTURE);
    }

    bool Renderer::RenderBackbufferOverlayPass(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        BackbufferOverlayCallback callback) {
        if (!command_buffer || !callback) {
            return false;
        }
        uint32_t width = 0;
        uint32_t height = 0;
        if (!BeginBackbufferLoadPass(
                command_buffer, image_index, &width, &height)) {
            return false;
        }
        command_buffer->SetViewport(
            0.0f, 0.0f, static_cast<float>(width),
            static_cast<float>(height));
        command_buffer->SetScissor(0, 0, width, height);
        callback(command_buffer);
        return EndBackbufferPass(command_buffer, image_index);
    }

    bool Renderer::RenderRuntimeOverlay(
        IRHICommandBuffer* command_buffer, uint32_t image_index,
        const RuntimeOverlayDrawData& draw_data) {
        if (!command_buffer || draw_data.pipeline == INVALID_PIPELINE ||
            draw_data.vertex_buffer == INVALID_BUFFER ||
            draw_data.index_buffer == INVALID_BUFFER ||
            draw_data.index_count == 0 || draw_data.batches.empty()) {
            return true;
        }
        auto pipeline_it = pipelines_.find(draw_data.pipeline);
        if (pipeline_it == pipelines_.end()) {
            return false;
        }
        IRHIBuffer* vertex_buffer = ResolveBuffer(draw_data.vertex_buffer);
        IRHIBuffer* index_buffer = ResolveBuffer(draw_data.index_buffer);
        if (!vertex_buffer || !index_buffer) {
            return false;
        }
        PipelineResource& resource = pipeline_it->second;
        IRHIPipeline* pipeline = ResolveGraphicsPipeline(
            &resource, GetBackbufferFormat(), 1, false);
        if (!pipeline) {
            return false;
        }

        uint32_t width = 0;
        uint32_t height = 0;
        if (!BeginBackbufferLoadPass(
                command_buffer, image_index, &width, &height)) {
            return false;
        }
        command_buffer->SetViewport(
            0.0f, 0.0f, static_cast<float>(width),
            static_cast<float>(height));
        command_buffer->SetScissor(0, 0, width, height);
        command_buffer->BindPipeline(
            pipeline->GetNativeHandle(), pipeline->GetBindPoint());
        command_buffer->BindVertexBuffer(0, vertex_buffer, 0);
        command_buffer->BindIndexBuffer(index_buffer, 0);

        for (const OverlayGpuBatch& batch : draw_data.batches) {
            if (batch.index_count == 0) {
                continue;
            }
            TextureHandle texture = batch.texture;
            if (texture == INVALID_TEXTURE) {
                texture = draw_data.fallback_texture;
            }
            MaterialParameters material;
            material.SetTexture("gTexture", texture);
            if (!BindMaterialResources(
                    command_buffer, material, resource, pipeline, false)) {
                continue;
            }
            command_buffer->DrawIndexed(
                batch.index_count, 1, batch.first_index, 0, 0);
            if (performance_stats_) {
                performance_stats_->RecordDrawCall(
                    batch.index_count / 3, PerformanceDrawCategory::UI);
            }
        }

        return EndBackbufferPass(command_buffer, image_index);
    }

    void Renderer::AddDefaultFramePasses(
        RenderGraph* graph, uint32_t image_index) {
        if (deferred_rendering_ && deferred_rendering_->IsEnabled() &&
            deferred_rendering_->AddRenderGraphPasses(
                *graph, image_index, current_frame_data_)) {
            return;
        }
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
            LOG_ERROR("Invalid command buffer or swapchain");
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
            LOG_ERROR("Invalid swapchain image or view at index {}", image_index);
            return false;
        }
        RenderGraph local_graph;
        RenderGraph* active_graph = graph ? graph : &local_graph;
        AddDefaultFramePasses(active_graph, image_index);
        if (late_render_graph_callback_) {
            late_render_graph_callback_(
                *active_graph, current_frame_data_, image_index);
        }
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
                                   uint32_t color_attachment_count,
                                   bool has_depth) {
        auto pipeline_it = pipelines_.find(draw_call.pipeline);
        auto mesh_it = meshes_.find(draw_call.mesh);

        if (pipeline_it == pipelines_.end() || mesh_it == meshes_.end()) {
            LOG_WARN("Invalid pipeline or mesh in draw call");
            return;
        }

        auto& pipeline_resource = pipeline_it->second;
        const auto& mesh_resource = mesh_it->second;
        if (draw_call.instance_count == 0) {
            return;
        }

        IRHIPipeline* pipeline = ResolveGraphicsPipeline(
            &pipeline_resource, color_format, color_attachment_count,
            has_depth);
        if (!pipeline || !pipeline->GetNativeHandle()) {
            LOG_ERROR("Pipeline has invalid native handle");
            return;
        }

        const float normalized_x = Clamp(viewport.x, 0.0f, 1.0f);
        const float normalized_y = Clamp(viewport.y, 0.0f, 1.0f);
        const float normalized_right =
            Clamp(viewport.x + viewport.width, normalized_x, 1.0f);
        const float normalized_bottom =
            Clamp(viewport.y + viewport.height, normalized_y, 1.0f);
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
                LOG_WARN("Invalid instance buffer in draw call");
                return;
            }
            const size_t required_size =
                sizeof(InstanceData) * draw_call.instance_count;
            if (!instance_buffer->second.buffer ||
                required_size > instance_buffer->second.buffer->GetSize()) {
                LOG_WARN(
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
            LOG_WARN(
                "Draw call requests {} instances without an instance buffer",
                draw_call.instance_count);
        }

        if (!BindMaterialResources(
                command_buffer, draw_material, pipeline_resource,
                pipeline, true)) {
            return;
        }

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

        const MeshResource::SubmeshRange& draw_range =
            ResolveDrawRange(mesh_resource, draw_call.submesh_index);

        if (mesh_resource.index_count > 0 && mesh_resource.index_buffer) {
            const uint32_t index_count = draw_range.index_count > 0 ?
                draw_range.index_count : mesh_resource.index_count;
            if (index_count == 0) {
                return;
            }
            command_buffer->BindIndexBuffer(mesh_resource.index_buffer.get(), 0);
            command_buffer->DrawIndexed(
                index_count, instance_count, draw_range.first_index,
                draw_range.vertex_offset, 0);
            if (performance_stats_) {
                const uint64_t triangles =
                    pipeline_resource.topology == Topology::TriangleList ?
                    static_cast<uint64_t>(index_count / 3) *
                        instance_count : 0;
                performance_stats_->RecordDrawCall(triangles);
            }
        } else {
            const uint32_t vertex_count = draw_range.vertex_count > 0 ?
                draw_range.vertex_count : mesh_resource.vertex_count;
            if (vertex_count == 0) {
                return;
            }
            command_buffer->Draw(
                vertex_count, instance_count, draw_range.first_vertex, 0);
            if (performance_stats_) {
                const uint64_t triangles =
                    pipeline_resource.topology == Topology::TriangleList ?
                    static_cast<uint64_t>(vertex_count / 3) *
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
        const RHIBackend backend = device_ ?
            device_->GetBackend() : RHIBackend::Vulkan;
        if (!ReflectShaderLayoutWithSlang(
                file_path, entry_point, backend, out_layout, out_stage)) {
            return false;
        }

        LOG_DEBUG("Shader reflected with Slang: {} (push={} bytes, descriptors={})",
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
        merged.vertex_push_constant_binding =
            vertex_layout.vertex_push_constant_binding;
        merged.fragment_push_constant_binding =
            fragment_layout.fragment_push_constant_binding;
        merged.compute_push_constant_binding =
            vertex_layout.compute_push_constant_binding;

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
        const Mat4& world_matrix = draw_call.transform.GetWorldMatrix();
        if (const auto* property = FindProperty(layout, "modelMatrix")) {
            CopyPropertyValue(push_data, property, world_matrix);
        }
        if (const auto* property = FindProperty(layout, "viewProjMatrix")) {
            CopyPropertyValue(push_data, property, frame.view_proj);
        }
        if (const auto* property = FindProperty(layout, "viewMatrix")) {
            CopyPropertyValue(push_data, property, frame.view);
        }
        if (const auto* property = FindProperty(layout, "projectionMatrix")) {
            CopyPropertyValue(push_data, property, frame.projection);
        }
        if (const auto* property = FindProperty(layout, "inverseViewProjMatrix")) {
            const Mat4 inverse_view_proj = Inverse(frame.view_proj);
            CopyPropertyValue(push_data, property, inverse_view_proj);
        }
        if (const auto* property = FindProperty(layout, "cameraPos")) {
            const Vec3& camera_pos = frame.camera_pos;
            CopyPropertyValue(push_data, property, camera_pos);
        }
        if (const auto* property = FindProperty(layout, "time")) {
            CopyPropertyValue(push_data, property, frame.time);
        }
        if (!current_frame_data_.directional_lights.empty()) {
            const DirectionalLight& light = current_frame_data_.directional_lights.front();
            if (const auto* property = FindProperty(layout, "lightDir")) {
                CopyPropertyValue(push_data, property, light.direction);
            }
            if (const auto* property = FindProperty(layout, "lightColor")) {
                CopyPropertyValue(push_data, property, light.color);
            }
            if (const auto* property = FindProperty(layout, "lightIntensity")) {
                CopyPropertyValue(push_data, property, light.intensity);
            }
        }
        if (const auto* property = FindProperty(layout, "ambientColor")) {
            CopyPropertyValue(push_data, property, current_frame_data_.ambient.color);
        }
        if (const auto* property = FindProperty(layout, "iblIntensity")) {
            CopyPropertyValue(push_data, property, current_frame_data_.environment.intensity);
        }
        if (const auto* property = FindProperty(layout, "useIBL")) {
            const int32_t use_ibl =
                current_frame_data_.environment.irradiance != INVALID_TEXTURE &&
                current_frame_data_.environment.prefiltered != INVALID_TEXTURE &&
                current_frame_data_.environment.brdf_lut != INVALID_TEXTURE ? 1 : 0;
            CopyPropertyValue(push_data, property, use_ibl);
        }
        if (const auto* property = FindProperty(layout, "fogColor")) {
            CopyPropertyValue(push_data, property, current_frame_data_.fog.color);
        }
        if (const auto* property = FindProperty(layout, "fogDensity")) {
            CopyPropertyValue(
                push_data, property, current_frame_data_.fog.density);
        }
        if (const auto* property = FindProperty(layout, "fogStart")) {
            CopyPropertyValue(push_data, property, current_frame_data_.fog.start);
        }
        if (const auto* property = FindProperty(layout, "fogEnd")) {
            CopyPropertyValue(push_data, property, current_frame_data_.fog.end);
        }
        const int32_t use_fog = current_frame_data_.fog.enabled ? 1 : 0;
        if (const auto* property = FindProperty(layout, "useFog")) {
            CopyPropertyValue(push_data, property, use_fog);
        }
        if (const auto* property = FindProperty(layout, "fogEnabled")) {
            CopyPropertyValue(push_data, property, use_fog);
        }
    }

    void Renderer::ApplyMaterialPushConstants(std::vector<uint8_t>& push_data, const ShaderLayout& layout,
                                              const MaterialParameters& material) const {
        for (const auto& property : layout.push_constant_properties) {
            if (IsRendererOwnedPushConstant(property.name)) {
                continue;
            }
            const MaterialValue* value = material.GetValue(property.name);
            if (!value) continue;

            uint32_t copy_size = std::min<uint32_t>(
                property.size, static_cast<uint32_t>(value->data.size()));
            if (copy_size == 0) continue;
            CopyBytes(push_data, property.offset, copy_size, value->data.data());
        }
    }
}
