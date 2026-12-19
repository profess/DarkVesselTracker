#include "IngestionLayer/EventQueue/ConcurrentQueue.h"

#include <gtest/gtest.h>

#include <thread>
#include <vector>

TEST(ConcurrentQueueTest, TryPopIsFifoAndFailsWhenEmpty) {
    ConcurrentQueue<int> q;
    int out = 0;
    EXPECT_FALSE(q.try_pop(out));
    q.push(1);
    q.push(2);
    ASSERT_TRUE(q.try_pop(out));
    EXPECT_EQ(out, 1);
    ASSERT_TRUE(q.try_pop(out));
    EXPECT_EQ(out, 2);
}

TEST(ConcurrentQueueTest, WaitPopDrainsRemainingItemsAfterClose) {
    ConcurrentQueue<int> q;
    q.push(7);
    q.push(8);
    q.close();
    int out = 0;
    ASSERT_TRUE(q.wait_pop(out));
    EXPECT_EQ(out, 7);
    ASSERT_TRUE(q.wait_pop(out));
    EXPECT_EQ(out, 8);
    EXPECT_FALSE(q.wait_pop(out));
}

TEST(ConcurrentQueueTest, ConsumerSeesEveryItemFromMultipleProducers) {
    ConcurrentQueue<int> q;
    constexpr int kProducers = 4, kPerProducer = 5000;
    long long sum = 0;
    int count = 0;
    std::thread consumer([&] {
        int v;
        while (q.wait_pop(v)) { sum += v; ++count; }
    });
    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p) {
        producers.emplace_back([&q] { for (int i = 1; i <= kPerProducer; ++i) q.push(i); });
    }
    for (auto& t : producers) t.join();
    q.close();
    consumer.join();
    EXPECT_EQ(count, kProducers * kPerProducer);
    EXPECT_EQ(sum, 1LL * kProducers * kPerProducer * (kPerProducer + 1) / 2);
}
