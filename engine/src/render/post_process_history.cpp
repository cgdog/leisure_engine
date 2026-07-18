#include "leisure/render/post_process_history.h"

#include <utility>

#include "leisure/render/renderer.h"

namespace leisure {
namespace {

void HashCombine(size_t* seed, size_t value) {
    *seed ^= value + 0x9e3779b9u + (*seed << 6u) + (*seed >> 2u);
}

} // namespace

size_t PostProcessHistoryKeyHash::operator()(
    const PostProcessHistoryKey& key) const noexcept {
    size_t hash = std::hash<uint64_t>{}(key.view_id);
    HashCombine(&hash, std::hash<std::string>{}(key.effect_id));
    HashCombine(&hash, std::hash<std::string>{}(key.slot));
    return hash;
}

PostProcessHistoryRegistry::~PostProcessHistoryRegistry() { Cleanup(); }

bool PostProcessHistoryRegistry::Initialize(IRenderer* renderer) {
    if (!renderer) {
        return false;
    }
    return Initialize(
        [renderer](const RenderTextureDesc& desc) {
            return renderer->CreateRenderTexture(desc);
        },
        [renderer](TextureHandle texture) { renderer->DestroyTexture(texture); });
}

bool PostProcessHistoryRegistry::Initialize(
    CreateTextureCallback create_texture,
    DestroyTextureCallback destroy_texture) {
    Cleanup();
    if (!create_texture || !destroy_texture) {
        return false;
    }
    create_texture_ = std::move(create_texture);
    destroy_texture_ = std::move(destroy_texture);
    return true;
}

void PostProcessHistoryRegistry::Cleanup() {
    for (auto& [key, entry] : entries_) {
        (void)key;
        DestroyEntry(&entry);
    }
    entries_.clear();
    create_texture_ = {};
    destroy_texture_ = {};
}

bool PostProcessHistoryRegistry::Compatible(
    const RenderTextureDesc& lhs, const RenderTextureDesc& rhs) {
    return lhs.width == rhs.width && lhs.height == rhs.height &&
           lhs.mip_levels == rhs.mip_levels &&
           lhs.array_layers == rhs.array_layers && lhs.format == rhs.format &&
           lhs.sampled == rhs.sampled && lhs.filter == rhs.filter &&
           lhs.address_mode == rhs.address_mode &&
           lhs.optimized_clear_value == rhs.optimized_clear_value;
}

void PostProcessHistoryRegistry::DestroyEntry(Entry* entry) {
    if (!entry || !destroy_texture_) {
        return;
    }
    for (TextureHandle& texture : entry->textures) {
        if (texture != INVALID_TEXTURE) {
            destroy_texture_(texture);
            texture = INVALID_TEXTURE;
        }
    }
    entry->valid = false;
}

PostProcessHistoryPair PostProcessHistoryRegistry::Acquire(
    RenderGraph& graph, const PostProcessHistoryKey& key,
    const RenderTextureDesc& desc) {
    if (!create_texture_ || !destroy_texture_ || key.effect_id.empty() ||
        desc.width == 0 || desc.height == 0 || desc.mip_levels == 0 ||
        desc.array_layers == 0) {
        return {};
    }

    Entry& entry = entries_[key];
    if (!Compatible(entry.desc, desc) ||
        entry.textures[0] == INVALID_TEXTURE ||
        entry.textures[1] == INVALID_TEXTURE) {
        DestroyEntry(&entry);
        entry.desc = desc;
        entry.read_index = 0;
        entry.textures[0] = create_texture_(desc);
        entry.textures[1] = create_texture_(desc);
        if (entry.textures[0] == INVALID_TEXTURE ||
            entry.textures[1] == INVALID_TEXTURE) {
            DestroyEntry(&entry);
            entries_.erase(key);
            return {};
        }
    }

    RenderGraphTextureImportDesc import_desc;
    import_desc.texture = desc;
    import_desc.initial_state = RenderGraphResourceState::SampledTextureRead;
    import_desc.final_state = RenderGraphResourceState::SampledTextureRead;
    const RenderGraphTextureView read =
        graph.ImportTexture(entry.textures[entry.read_index], import_desc);
    const RenderGraphTextureView write =
        graph.ImportTexture(entry.textures[1u - entry.read_index], import_desc);
    return {
        .read = read,
        .write = write,
        .read_valid = entry.valid,
    };
}

bool PostProcessHistoryRegistry::Commit(const PostProcessHistoryKey& key) {
    auto found = entries_.find(key);
    if (found == entries_.end()) {
        return false;
    }
    found->second.read_index = 1u - found->second.read_index;
    found->second.valid = true;
    return true;
}

bool PostProcessHistoryRegistry::ScheduleCommit(
    RenderGraph& graph, const PostProcessHistoryKey& key) {
    const auto found = entries_.find(key);
    if (found == entries_.end()) {
        return false;
    }
    const TextureHandle write_handle =
        found->second.textures[1u - found->second.read_index];
    RenderGraphTextureView write;
    write.imported_texture = write_handle;
    graph.AddPass(
        "Commit History: " + key.effect_id + "/" + key.slot,
        [write](RenderGraphPassBuilder& builder) {
            builder.SetSideEffect();
            builder.ReadSampledTexture(write);
        },
        [this, key](const RenderGraphContext&) { return Commit(key); });
    return true;
}

bool PostProcessHistoryRegistry::Invalidate(
    const PostProcessHistoryKey& key) {
    auto found = entries_.find(key);
    if (found == entries_.end()) {
        return false;
    }
    found->second.valid = false;
    return true;
}

bool PostProcessHistoryRegistry::Remove(const PostProcessHistoryKey& key) {
    auto found = entries_.find(key);
    if (found == entries_.end()) {
        return false;
    }
    DestroyEntry(&found->second);
    entries_.erase(found);
    return true;
}

size_t PostProcessHistoryRegistry::RemoveView(uint64_t view_id) {
    size_t removed = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->first.view_id != view_id) {
            ++it;
            continue;
        }
        DestroyEntry(&it->second);
        it = entries_.erase(it);
        ++removed;
    }
    return removed;
}

} // namespace leisure
