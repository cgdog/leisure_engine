#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace leisure {

/**
 * @brief Bounded MPMC lock-free queue.
 *
 * This queue is intended for fixed-capacity hot paths such as render job
 * dispatch. Push/pop never allocate and never block; callers decide how to
 * handle full or empty states.
 */
template <typename T, std::size_t Capacity>
class LockFreeQueue {
public:
    static_assert(Capacity >= 2, "LockFreeQueue capacity must be at least 2");
    static_assert((Capacity & (Capacity - 1)) == 0,
                  "LockFreeQueue capacity must be a power of two");

    /** Constructs an empty queue and initializes per-slot sequence state. */
    LockFreeQueue() {
        for (std::size_t i = 0; i < Capacity; ++i) {
            cells_[i].sequence.store(i, std::memory_order_relaxed);
        }
    }

    LockFreeQueue(const LockFreeQueue&) = delete;
    LockFreeQueue& operator=(const LockFreeQueue&) = delete;

    /** Destroys any values that remain in the queue. */
    ~LockFreeQueue() { Clear(); }

    /** Attempts to copy or move one value into the queue. */
    bool TryPush(const T& value) { return Emplace(value); }

    bool TryPush(T&& value) { return Emplace(std::move(value)); }

    /** Constructs a value in-place; returns false when the queue is full. */
    template <typename... Args>
    bool Emplace(Args&&... args) {
        Cell* cell = nullptr;
        std::size_t position =
            enqueue_position_.value.load(std::memory_order_relaxed);
        for (;;) {
            cell = &cells_[position & kMask];
            const std::size_t sequence =
                cell->sequence.load(std::memory_order_acquire);
            const intptr_t difference =
                static_cast<intptr_t>(sequence) -
                static_cast<intptr_t>(position);
            if (difference == 0) {
                if (enqueue_position_.value.compare_exchange_weak(
                        position, position + 1, std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                    break;
                }
            } else if (difference < 0) {
                return false;
            } else {
                position =
                    enqueue_position_.value.load(std::memory_order_relaxed);
            }
        }

        new (cell->Data()) T(std::forward<Args>(args)...);
        cell->sequence.store(position + 1, std::memory_order_release);
        return true;
    }

    /** Moves the oldest value into out; returns false when empty/invalid. */
    bool TryPop(T* out) {
        if (!out) {
            return false;
        }

        Cell* cell = nullptr;
        std::size_t position =
            dequeue_position_.value.load(std::memory_order_relaxed);
        for (;;) {
            cell = &cells_[position & kMask];
            const std::size_t sequence =
                cell->sequence.load(std::memory_order_acquire);
            const intptr_t difference =
                static_cast<intptr_t>(sequence) -
                static_cast<intptr_t>(position + 1);
            if (difference == 0) {
                if (dequeue_position_.value.compare_exchange_weak(
                        position, position + 1, std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                    break;
                }
            } else if (difference < 0) {
                return false;
            } else {
                position =
                    dequeue_position_.value.load(std::memory_order_relaxed);
            }
        }

        T* value = cell->Data();
        *out = std::move(*value);
        value->~T();
        cell->sequence.store(position + Capacity, std::memory_order_release);
        return true;
    }

    /** Returns an instantaneous best-effort empty check. */
    bool Empty() const { return ApproxSize() == 0; }

    /** Returns a concurrency-safe approximate number of queued values. */
    std::size_t ApproxSize() const {
        const std::size_t enqueue =
            enqueue_position_.value.load(std::memory_order_acquire);
        const std::size_t dequeue =
            dequeue_position_.value.load(std::memory_order_acquire);
        return enqueue >= dequeue ? enqueue - dequeue : 0;
    }

    /** Pops and destroys all currently observable values. */
    void Clear() {
        while (DiscardOne()) {
        }
    }

private:
    static constexpr std::size_t kMask = Capacity - 1;
    static constexpr std::size_t kCacheLineSize = 64;
    static_assert(sizeof(std::atomic<std::size_t>) <= kCacheLineSize);

    struct Cell {
        std::atomic<std::size_t> sequence;
        typename std::aligned_storage<sizeof(T), alignof(T)>::type storage;

        T* Data() {
            return reinterpret_cast<T*>(&storage);
        }
    };

    struct alignas(kCacheLineSize) CacheLinePosition {
        std::atomic<std::size_t> value{0};
        std::array<std::byte,
                   kCacheLineSize - sizeof(std::atomic<std::size_t>)>
            padding{};
    };
    static_assert(sizeof(CacheLinePosition) == kCacheLineSize);

    bool ClaimForPop(Cell** out_cell, std::size_t* out_position) {
        Cell* cell = nullptr;
        std::size_t position =
            dequeue_position_.value.load(std::memory_order_relaxed);
        for (;;) {
            cell = &cells_[position & kMask];
            const std::size_t sequence =
                cell->sequence.load(std::memory_order_acquire);
            const intptr_t difference =
                static_cast<intptr_t>(sequence) -
                static_cast<intptr_t>(position + 1);
            if (difference == 0) {
                if (dequeue_position_.value.compare_exchange_weak(
                        position, position + 1, std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                    *out_cell = cell;
                    *out_position = position;
                    return true;
                }
            } else if (difference < 0) {
                return false;
            } else {
                position =
                    dequeue_position_.value.load(std::memory_order_relaxed);
            }
        }
    }

    bool DiscardOne() {
        Cell* cell = nullptr;
        std::size_t position = 0;
        if (!ClaimForPop(&cell, &position)) {
            return false;
        }
        cell->Data()->~T();
        cell->sequence.store(position + Capacity, std::memory_order_release);
        return true;
    }

    alignas(kCacheLineSize) std::array<Cell, Capacity> cells_;
    CacheLinePosition enqueue_position_;
    CacheLinePosition dequeue_position_;
};

}  // namespace leisure
