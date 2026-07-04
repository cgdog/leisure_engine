#include <leisure/core/lock_free_queue.h>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

using leisure::LockFreeQueue;

TEST(LockFreeQueueTests, PushPopPreservesOrderForSingleThread) {
    LockFreeQueue<int, 4> queue;

    EXPECT_TRUE(queue.Empty());
    EXPECT_TRUE(queue.TryPush(1));
    EXPECT_TRUE(queue.TryPush(2));
    EXPECT_TRUE(queue.TryPush(3));
    EXPECT_TRUE(queue.TryPush(4));
    EXPECT_FALSE(queue.TryPush(5));
    EXPECT_GE(queue.ApproxSize(), 4u);

    int value = 0;
    EXPECT_TRUE(queue.TryPop(&value));
    EXPECT_EQ(value, 1);
    EXPECT_TRUE(queue.TryPop(&value));
    EXPECT_EQ(value, 2);
    EXPECT_TRUE(queue.TryPop(&value));
    EXPECT_EQ(value, 3);
    EXPECT_TRUE(queue.TryPop(&value));
    EXPECT_EQ(value, 4);
    EXPECT_FALSE(queue.TryPop(&value));
}

TEST(LockFreeQueueTests, SupportsMoveOnlyPayloads) {
    LockFreeQueue<std::unique_ptr<int>, 4> queue;

    EXPECT_TRUE(queue.TryPush(std::make_unique<int>(42)));

    std::unique_ptr<int> value;
    EXPECT_TRUE(queue.TryPop(&value));
    ASSERT_TRUE(value);
    EXPECT_EQ(*value, 42);
    EXPECT_TRUE(queue.Empty());
}

TEST(LockFreeQueueTests, MultipleProducersAndConsumersDoNotLoseItems) {
    constexpr uint32_t kProducerCount = 4;
    constexpr uint32_t kConsumerCount = 4;
    constexpr uint32_t kItemsPerProducer = 4000;
    constexpr uint32_t kItemCount = kProducerCount * kItemsPerProducer;

    LockFreeQueue<uint32_t, 1024> queue;
    std::array<std::atomic<uint32_t>, kItemCount> seen;
    for (auto& count : seen) {
        count.store(0, std::memory_order_relaxed);
    }

    std::atomic<uint32_t> produced{0};
    std::atomic<uint32_t> consumed{0};
    std::atomic<uint32_t> out_of_range{0};
    std::atomic<bool> producers_done{false};

    std::vector<std::thread> producers;
    producers.reserve(kProducerCount);
    for (uint32_t producer = 0; producer < kProducerCount; ++producer) {
        producers.emplace_back([&, producer]() {
            const uint32_t begin = producer * kItemsPerProducer;
            const uint32_t end = begin + kItemsPerProducer;
            for (uint32_t value = begin; value < end; ++value) {
                while (!queue.TryPush(value)) {
                    std::this_thread::yield();
                }
                produced.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }

    std::vector<std::thread> consumers;
    consumers.reserve(kConsumerCount);
    for (uint32_t consumer = 0; consumer < kConsumerCount; ++consumer) {
        (void)consumer;
        consumers.emplace_back([&]() {
            uint32_t value = 0;
            while (!producers_done.load(std::memory_order_acquire) ||
                   consumed.load(std::memory_order_relaxed) < kItemCount) {
                if (queue.TryPop(&value)) {
                    if (value < kItemCount) {
                        seen[value].fetch_add(1, std::memory_order_relaxed);
                    } else {
                        out_of_range.fetch_add(1, std::memory_order_relaxed);
                    }
                    consumed.fetch_add(1, std::memory_order_relaxed);
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (std::thread& producer : producers) {
        producer.join();
    }
    producers_done.store(true, std::memory_order_release);
    for (std::thread& consumer : consumers) {
        consumer.join();
    }

    EXPECT_EQ(produced.load(), kItemCount);
    EXPECT_EQ(consumed.load(), kItemCount);
    EXPECT_EQ(out_of_range.load(), 0u);
    for (const auto& count : seen) {
        EXPECT_EQ(count.load(std::memory_order_relaxed), 1u);
    }
}
