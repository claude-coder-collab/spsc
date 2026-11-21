#include <spsc/Queue.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <thread>

namespace
{

constexpr int itemCount{ 200'000 };

void pushBlocking(spsc::Queue<int>& queue, int value)
{
    while (!queue.push(value))
        std::this_thread::yield();
}

bool consumeInOrder(spsc::Queue<int>& queue, bool useDrain)
{
    int expected{ 0 };
    bool inOrder{ true };
    while (expected < itemCount)
    {
        if (useDrain)
        {
            const std::size_t drained{ queue.drain([&](int value) { inOrder = inOrder && value == expected++; }) };
            if (drained == 0)
                std::this_thread::yield();
        }
        else if (const auto value{ queue.pop() })
        {
            inOrder = inOrder && *value == expected++;
        }
        else
        {
            std::this_thread::yield();
        }
    }
    return inOrder;
}

}

TEST_CASE("One producer and one consumer thread pass every item in order", "[threads]")
{
    const bool useDrain{ GENERATE(false, true) };
    spsc::Queue<int> queue{ 64 };

    std::thread producer{ [&] {
        for (int i{ 0 }; i < itemCount; ++i)
            pushBlocking(queue, i);
    } };
    const bool inOrder{ consumeInOrder(queue, useDrain) };
    producer.join();

    CHECK(inOrder);
    CHECK(queue.getNumReady() == 0U);
}

TEST_CASE("The producer may move between threads that never overlap", "[threads]")
{
    constexpr int handOffs{ 50 };
    constexpr int perThread{ itemCount / handOffs };
    static_assert(perThread * handOffs == itemCount);
    spsc::Queue<int> queue{ 16 };

    std::thread host{ [&] {
        for (int block{ 0 }; block < handOffs; ++block)
        {
            std::thread worker{ [&queue, block] {
                for (int i{ 0 }; i < perThread; ++i)
                    pushBlocking(queue, (block * perThread) + i);
            } };
            worker.join();
        }
    } };
    const bool inOrder{ consumeInOrder(queue, false) };
    host.join();

    CHECK(inOrder);
}
