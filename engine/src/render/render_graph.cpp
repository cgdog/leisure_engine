#include "leisure/render/render_graph.h"

#include <algorithm>
#include <queue>
#include <unordered_map>
#include <unordered_set>

#include <spdlog/spdlog.h>

namespace leisure {
namespace {

uint64_t ResourceKey(const RenderGraphResource& resource) {
    if (resource.type == RenderGraphResourceType::Backbuffer) {
        return uint64_t{1} << 63;
    }
    return static_cast<uint64_t>(resource.texture);
}

bool IsWrite(RenderGraphTextureAccess access) {
    return access != RenderGraphTextureAccess::Read;
}

}  // namespace

void RenderGraphPassBuilder::ReadTexture(TextureHandle texture) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            RenderGraphResource::Texture(texture),
            RenderGraphTextureAccess::Read,
        });
    }
}

void RenderGraphPassBuilder::WriteColor(TextureHandle texture) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            RenderGraphResource::Texture(texture),
            RenderGraphTextureAccess::ColorAttachment,
        });
    }
}

void RenderGraphPassBuilder::WriteDepth(TextureHandle texture) {
    if (texture != INVALID_TEXTURE) {
        uses_.push_back({
            RenderGraphResource::Texture(texture),
            RenderGraphTextureAccess::DepthAttachment,
        });
    }
}

void RenderGraphPassBuilder::WriteBackbuffer() {
    uses_.push_back({
        RenderGraphResource::Backbuffer(),
        RenderGraphTextureAccess::Present,
    });
}

void RenderGraph::AddPass(std::string name, SetupCallback setup,
                          ExecuteCallback execute) {
    RenderGraphPassBuilder builder;
    if (setup) {
        setup(builder);
    }
    passes_.push_back({
        .name = std::move(name),
        .uses = std::move(builder.uses_),
        .execute = std::move(execute),
    });
}

std::vector<uint32_t> RenderGraph::Compile() const {
    const uint32_t pass_count = static_cast<uint32_t>(passes_.size());
    std::vector<std::unordered_set<uint32_t>> edges(pass_count);
    std::vector<uint32_t> indegree(pass_count, 0);
    std::unordered_map<uint64_t, uint32_t> last_writer;
    std::unordered_map<uint64_t, std::vector<uint32_t>> readers;

    auto add_edge = [&](uint32_t from, uint32_t to) {
        if (from == to || !edges[from].insert(to).second) {
            return;
        }
        ++indegree[to];
    };

    for (uint32_t pass_index = 0; pass_index < pass_count; ++pass_index) {
        for (const auto& use : passes_[pass_index].uses) {
            const uint64_t key = ResourceKey(use.resource);
            const auto writer = last_writer.find(key);
            if (writer != last_writer.end()) {
                add_edge(writer->second, pass_index);
            }

            if (IsWrite(use.access)) {
                auto reader_it = readers.find(key);
                if (reader_it != readers.end()) {
                    for (uint32_t reader : reader_it->second) {
                        add_edge(reader, pass_index);
                    }
                    reader_it->second.clear();
                }
                last_writer[key] = pass_index;
            } else {
                readers[key].push_back(pass_index);
            }
        }
    }

    std::priority_queue<uint32_t, std::vector<uint32_t>,
                        std::greater<uint32_t>>
        ready;
    for (uint32_t i = 0; i < pass_count; ++i) {
        if (indegree[i] == 0) {
            ready.push(i);
        }
    }

    std::vector<uint32_t> order;
    order.reserve(pass_count);
    while (!ready.empty()) {
        const uint32_t pass_index = ready.top();
        ready.pop();
        order.push_back(pass_index);
        for (uint32_t dependent : edges[pass_index]) {
            if (--indegree[dependent] == 0) {
                ready.push(dependent);
            }
        }
    }

    if (order.size() != pass_count) {
        SPDLOG_ERROR("RenderGraph contains a dependency cycle");
        return {};
    }
    return order;
}

bool RenderGraph::Execute(const RenderGraphContext& context) {
    const std::vector<uint32_t> order = Compile();
    if (order.size() != passes_.size()) {
        return false;
    }
    for (uint32_t pass_index : order) {
        const Pass& pass = passes_[pass_index];
        if (pass.execute && !pass.execute(context)) {
            SPDLOG_ERROR("RenderGraph pass failed: {}", pass.name);
            return false;
        }
    }
    return true;
}

void RenderGraph::Clear() {
    passes_.clear();
}

}  // namespace leisure
