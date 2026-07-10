#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace leisure {

/** Invalid slot index used by SceneNodeHandle. */
inline constexpr uint32_t kInvalidSceneNodeIndex =
    std::numeric_limits<uint32_t>::max();

/** Opaque generational handle to a Scene-owned node. */
struct SceneNodeHandle {
    /** Scene slot index, or kInvalidSceneNodeIndex. */
    uint32_t index = kInvalidSceneNodeIndex;
    /** Nonzero generation that rejects stale handles. */
    uint32_t generation = 0;

    /** Returns whether index and generation form a usable handle. */
    bool IsValid() const {
        return index != kInvalidSceneNodeIndex && generation != 0;
    }

    explicit operator bool() const { return IsValid(); }
};

inline bool operator==(const SceneNodeHandle& lhs,
                       const SceneNodeHandle& rhs) {
    return lhs.index == rhs.index && lhs.generation == rhs.generation;
}

inline bool operator!=(const SceneNodeHandle& lhs,
                       const SceneNodeHandle& rhs) {
    return !(lhs == rhs);
}

/** Hash function for SceneNodeHandle associative containers. */
struct SceneNodeHandleHash {
    /** Returns a hash combining slot index and generation. */
    std::size_t operator()(const SceneNodeHandle& handle) const {
        const uint64_t packed =
            (static_cast<uint64_t>(handle.index) << 32u) |
            static_cast<uint64_t>(handle.generation);
        return static_cast<std::size_t>(
            packed ^ (packed >> 32u));
    }
};

}  // namespace leisure
