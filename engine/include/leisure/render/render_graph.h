#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "leisure/render/handles.h"

namespace leisure {

class IRHICommandBuffer;
class IRenderer;
struct RenderFrameData;

enum class RenderGraphResourceType : uint8_t {
    Texture,
    Backbuffer,
};

enum class RenderGraphTextureAccess : uint8_t {
    Read,
    ColorAttachment,
    DepthAttachment,
    Present,
};

struct RenderGraphResource {
    RenderGraphResourceType type = RenderGraphResourceType::Texture;
    TextureHandle texture = INVALID_TEXTURE;

    static RenderGraphResource Texture(TextureHandle handle) {
        return {RenderGraphResourceType::Texture, handle};
    }

    static RenderGraphResource Backbuffer() {
        return {RenderGraphResourceType::Backbuffer, INVALID_TEXTURE};
    }

    bool operator==(const RenderGraphResource& other) const {
        return type == other.type && texture == other.texture;
    }
};

struct RenderGraphContext {
    IRHICommandBuffer* command_buffer = nullptr;
    IRenderer* renderer = nullptr;
    const RenderFrameData* frame_data = nullptr;
    uint32_t image_index = 0;
    uint32_t frame_index = 0;
};

class RenderGraphPassBuilder {
public:
    void ReadTexture(TextureHandle texture);
    void WriteColor(TextureHandle texture);
    void WriteDepth(TextureHandle texture);
    void WriteBackbuffer();

private:
    friend class RenderGraph;

    struct ResourceUse {
        RenderGraphResource resource;
        RenderGraphTextureAccess access = RenderGraphTextureAccess::Read;
    };

    std::vector<ResourceUse> uses_;
};

class RenderGraph {
public:
    using SetupCallback = std::function<void(RenderGraphPassBuilder&)>;
    using ExecuteCallback = std::function<bool(const RenderGraphContext&)>;

    void AddPass(std::string name, SetupCallback setup,
                 ExecuteCallback execute);
    bool Execute(const RenderGraphContext& context);
    void Clear();
    bool Empty() const { return passes_.empty(); }

private:
    struct Pass {
        std::string name;
        std::vector<RenderGraphPassBuilder::ResourceUse> uses;
        ExecuteCallback execute;
    };

    std::vector<uint32_t> Compile() const;

    std::vector<Pass> passes_;
};

}  // namespace leisure
