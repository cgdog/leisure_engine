#pragma once

#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_constants.h"
#include <vector>
#include <cstddef>

namespace leisure {
    /**
     * @brief Helper class to build vertex layout descriptions.
     * 
     * Provides utilities for application code to define custom vertex formats
     * and generate RHI pipeline vertex input descriptions.
     */
    class VertexLayoutBuilder {
    public:
        /**
         * @brief Adds a vertex binding description.
         * 
         * @param binding Binding index.
         * @param stride Stride in bytes (size of one vertex).
         * @param input_rate Input rate (per-vertex or per-instance).
         * @return Reference to this builder for chaining.
         */
        VertexLayoutBuilder& AddBinding(uint32_t binding, uint32_t stride, uint32_t input_rate = InputRate::Vertex) {
            bindings_.push_back({binding, stride, input_rate});
            return *this;
        }

        /**
         * @brief Adds a vertex attribute description.
         * 
         * @param location Shader input location.
         * @param semantic Shader input semantic.
         * @param semantic_index Semantic index, such as TEXCOORD0.
         * @param binding Vertex buffer binding.
         * @param format Format of the attribute data.
         * @param offset Offset in bytes from start of vertex.
         * @return Reference to this builder for chaining.
         */
        VertexLayoutBuilder& AddAttribute(
            uint32_t location, RHIVertexSemantic semantic,
            uint32_t semantic_index, uint32_t binding, RHIFormat format,
            uint32_t offset) {
            attributes_.push_back({.location = location,
                                   .semantic = semantic,
                                   .semantic_index = semantic_index,
                                   .binding = binding,
                                   .offset = offset,
                                   .format = format});
            return *this;
        }

        /**
         * @brief Gets the vertex binding descriptions.
         */
        const std::vector<RHIVertexBinding>& GetBindings() const { return bindings_; }

        /**
         * @brief Gets the vertex attribute descriptions.
         */
        const std::vector<RHIVertexAttribute>& GetAttributes() const { return attributes_; }

        /**
         * @brief Resets the builder to empty state.
         */
        void Clear() {
            bindings_.clear();
            attributes_.clear();
        }

    private:
        std::vector<RHIVertexBinding> bindings_;
        std::vector<RHIVertexAttribute> attributes_;
    };
}
