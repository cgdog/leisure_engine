#pragma once

#include <memory>
#include <string>
#include <cstdint>
#include <algorithm>
#include <sstream>
#include <string_view>
#include <vector>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Shader stage enumeration.
     */
    enum class RHIShaderStage : uint32_t {
        Vertex,
        Fragment,
        Compute,
    };

    /**
     * @brief Backend shader artifact target.
     */
    enum class RHIShaderTarget : uint32_t {
        BackendDefault,
        SPIRV,
        MetalMSL,
        DXIL,
    };

    /**
     * @brief Shader preprocessor define used by a compiled artifact.
     */
    struct RHIShaderDefine {
        std::string name;
        std::string value;
    };

    /**
     * @brief Backend-independent description of a shader artifact.
     *
     * source_path names the authoring shader source when available, while
     * compiled_path names a backend artifact such as SPIR-V. Backends may also
     * consume in-memory target data through spirv_bytecode or target_source.
     */
    struct RHIShaderArtifact {
        RHIShaderStage stage = RHIShaderStage::Vertex;
        RHIShaderTarget target = RHIShaderTarget::BackendDefault;
        std::string source_path;
        std::string compiled_path;
        std::string entry_point = "main";
        std::string permutation_key;
        std::vector<RHIShaderDefine> defines;
        bool enable_debug_info = false;
        std::vector<uint32_t> spirv_bytecode;
        std::string target_source;
    };

    namespace shader_artifact_detail {
        constexpr uint64_t kFnvOffset = 14695981039346656037ull;
        constexpr uint64_t kFnvPrime = 1099511628211ull;

        inline uint64_t HashByte(uint64_t hash, uint8_t value) {
            return (hash ^ value) * kFnvPrime;
        }

        inline uint64_t HashString(std::string_view value) {
            uint64_t hash = kFnvOffset;
            for (char c : value) {
                hash = HashByte(hash, static_cast<uint8_t>(c));
            }
            return hash;
        }

        inline uint64_t HashWords(const std::vector<uint32_t>& words) {
            uint64_t hash = kFnvOffset;
            for (uint32_t word : words) {
                for (uint32_t shift = 0; shift < 32u; shift += 8u) {
                    hash = HashByte(
                        hash, static_cast<uint8_t>((word >> shift) & 0xffu));
                }
            }
            return hash;
        }

        inline void AppendKeyField(std::ostringstream& stream,
                                   std::string_view value) {
            stream << value.size() << ':' << value << '|';
        }
    }  // namespace shader_artifact_detail

    inline std::string BuildRHIShaderArtifactCacheKey(
        const RHIShaderArtifact& artifact) {
        std::ostringstream stream;
        stream << "stage=" << static_cast<uint32_t>(artifact.stage) << '|';
        stream << "target=" << static_cast<uint32_t>(artifact.target) << '|';
        shader_artifact_detail::AppendKeyField(stream, artifact.source_path);
        shader_artifact_detail::AppendKeyField(stream, artifact.compiled_path);
        shader_artifact_detail::AppendKeyField(stream, artifact.entry_point);
        shader_artifact_detail::AppendKeyField(
            stream, artifact.permutation_key);
        stream << "debug=" << (artifact.enable_debug_info ? 1 : 0) << '|';

        std::vector<RHIShaderDefine> sorted_defines = artifact.defines;
        std::sort(
            sorted_defines.begin(), sorted_defines.end(),
            [](const RHIShaderDefine& lhs, const RHIShaderDefine& rhs) {
                if (lhs.name != rhs.name) {
                    return lhs.name < rhs.name;
                }
                return lhs.value < rhs.value;
            });
        stream << "defines=" << sorted_defines.size() << '|';
        for (const RHIShaderDefine& define : sorted_defines) {
            shader_artifact_detail::AppendKeyField(stream, define.name);
            shader_artifact_detail::AppendKeyField(stream, define.value);
        }

        stream << "spirv_words=" << artifact.spirv_bytecode.size() << '|';
        stream << "spirv_hash="
               << shader_artifact_detail::HashWords(artifact.spirv_bytecode)
               << '|';
        stream << "target_source_size=" << artifact.target_source.size()
               << '|';
        stream << "target_source_hash="
               << shader_artifact_detail::HashString(artifact.target_source)
               << '|';
        return stream.str();
    }

    /**
     * @brief Abstract interface for RHI shader module.
     * 
     * Provides a backend-independent abstraction for compiled shader modules.
     */
    class IRHIShader {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIShader() = default;

        /**
         * @brief Gets the shader stage.
         * 
         * @return RHIShaderStage Shader stage.
         */
        virtual RHIShaderStage GetStage() const = 0;

        /**
         * @brief Returns whether the backend shader object was created successfully.
         */
        virtual bool IsValid() const = 0;

    protected:
        IRHIShader() = default;
    };

    /**
     * @brief Factory function to create a backend-specific shader from a typed artifact.
     *
     * @param device RHI device for resource creation.
     * @param artifact Shader source/artifact metadata and optional target data.
     * @return std::unique_ptr<IRHIShader> Backend-specific shader implementation.
     */
    std::unique_ptr<IRHIShader> CreateRHIShader(
        IRHIDevice* device, const RHIShaderArtifact& artifact);

    /**
     * @brief Compatibility wrapper for creating a shader from a compiled file path.
     * 
     * @param device RHI device for resource creation.
     * @param file_path Path to compiled shader binary.
     * @param stage Shader stage.
     * @return std::unique_ptr<IRHIShader> Backend-specific shader implementation.
     */
    std::unique_ptr<IRHIShader> CreateRHIShader(
        IRHIDevice* device, const std::string& file_path,
        RHIShaderStage stage);
}
