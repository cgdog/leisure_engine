#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>

#include "leisure/render/handles.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/render_texture.h"

namespace leisure {

class IRenderer;

/** Stable per-view identity of one temporal effect history slot. */
struct PostProcessHistoryKey {
    uint64_t view_id = 0;
    std::string effect_id;
    std::string slot = "main";

    bool operator==(const PostProcessHistoryKey&) const = default;
};

struct PostProcessHistoryKeyHash {
    size_t operator()(const PostProcessHistoryKey& key) const noexcept;
};

/** Imported read/write pair returned for the current frame. */
struct PostProcessHistoryPair {
    RenderGraphTextureView read;
    RenderGraphTextureView write;
    /** False until a previous frame has committed compatible contents. */
    bool read_valid = false;

    bool IsValid() const {
        return read.IsValid() && write.IsValid();
    }
};

/** Owns double-buffered persistent textures used by temporal effect nodes. */
class PostProcessHistoryRegistry {
  public:
    using CreateTextureCallback =
        std::function<TextureHandle(const RenderTextureDesc&)>;
    using DestroyTextureCallback = std::function<void(TextureHandle)>;

    PostProcessHistoryRegistry() = default;
    ~PostProcessHistoryRegistry();

    bool Initialize(IRenderer* renderer);
    bool Initialize(CreateTextureCallback create_texture,
                    DestroyTextureCallback destroy_texture);
    void Cleanup();

    /** Creates/reuses a pair and imports it with explicit graph state. */
    PostProcessHistoryPair Acquire(RenderGraph& graph,
                                   const PostProcessHistoryKey& key,
                                   const RenderTextureDesc& desc);
    /** Makes the current write texture readable on the next Acquire. */
    bool Commit(const PostProcessHistoryKey& key);
    /** Adds a graph pass that commits only after the history write succeeds. */
    bool ScheduleCommit(RenderGraph& graph,
                        const PostProcessHistoryKey& key);
    /** Invalidates contents while retaining compatible allocations. */
    bool Invalidate(const PostProcessHistoryKey& key);
    /** Destroys one history or all histories belonging to a view. */
    bool Remove(const PostProcessHistoryKey& key);
    size_t RemoveView(uint64_t view_id);
    size_t Size() const { return entries_.size(); }

  private:
    struct Entry {
        RenderTextureDesc desc;
        TextureHandle textures[2] = {INVALID_TEXTURE, INVALID_TEXTURE};
        uint32_t read_index = 0;
        bool valid = false;
    };

    static bool Compatible(const RenderTextureDesc& lhs,
                           const RenderTextureDesc& rhs);
    void DestroyEntry(Entry* entry);

    CreateTextureCallback create_texture_;
    DestroyTextureCallback destroy_texture_;
    std::unordered_map<PostProcessHistoryKey, Entry,
                       PostProcessHistoryKeyHash>
        entries_;
};

} // namespace leisure
