#pragma once

#include <leisure/render/shader_asset.h>
#include <leisure/rhi/rhi_buffer.h>
#include <algorithm>
#include <memory>
#include <vector>

namespace leisure {

// The owning renderer feeds only fence-complete slot notifications. Keeping
// native buffers here lets submitted descriptors outlive public handle removal.
class BufferRetirementQueue {
public:
    void Retire(std::unique_ptr<IRHIBuffer> buffer, uint32_t frame_slot_count) {
        if (!buffer || frame_slot_count == 0) return;
        pending_.push_back({std::move(buffer), FrameSlotRetirement(frame_slot_count)});
    }
    void Complete(uint32_t frame_slot) {
        for (auto& entry : pending_) entry.retirement.Complete(frame_slot);
        std::erase_if(pending_, [](const Entry& entry) { return entry.retirement.IsReady(); });
    }
    // Valid only after the renderer's GPU idle boundary or during shutdown.
    void Clear() { pending_.clear(); }
    size_t Size() const { return pending_.size(); }
private:
    struct Entry {
        std::unique_ptr<IRHIBuffer> buffer;
        FrameSlotRetirement retirement;
    };
    std::vector<Entry> pending_;
};

} // namespace leisure
