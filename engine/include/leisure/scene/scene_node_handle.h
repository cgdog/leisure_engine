#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace leisure {

inline constexpr uint32_t kInvalidSceneNodeIndex =
    std::numeric_limits<uint32_t>::max();

struct SceneNodeHandle {
    uint32_t index = kInvalidSceneNodeIndex;
    uint32_t generation = 0;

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

struct SceneNodeHandleHash {
    std::size_t operator()(const SceneNodeHandle& handle) const {
        const uint64_t packed =
            (static_cast<uint64_t>(handle.index) << 32u) |
            static_cast<uint64_t>(handle.generation);
        return static_cast<std::size_t>(
            packed ^ (packed >> 32u));
    }
};

}  // namespace leisure
