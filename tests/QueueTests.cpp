#include <spsc/Queue.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <stdexcept>
#include <vector>

namespace
{

struct Event
{
    int note{ 0 };
    double targetTimeMs{ 0.0 };
};

}

TEST_CASE("A new queue is empty with the requested capacity", "[queue]")
{
    spsc::Queue<int> queue{ 4 };

    CHECK(queue.getCapacity() == 4U);
    CHECK(queue.getNumReady() == 0U);
    CHECK(queue.getFreeSpace() == 4U);
    CHECK_FALSE(queue.pop().has_value());
}

TEST_CASE("A zero capacity is rejected", "[queue]")
{
    CHECK_THROWS_AS(spsc::Queue<int>{ 0 }, std::invalid_argument);
}

TEST_CASE("Items come out in the order they went in", "[queue]")
{
    spsc::Queue<int> queue{ 8 };

    for (int i{ 0 }; i < 5; ++i)
        REQUIRE(queue.push(i));

    CHECK(queue.getNumReady() == 5U);
    for (int i{ 0 }; i < 5; ++i)
        CHECK(queue.pop() == i);
    CHECK_FALSE(queue.pop().has_value());
}

TEST_CASE("Pushing to a full queue fails and changes nothing", "[queue]")
{
    spsc::Queue<int> queue{ 3 };

    REQUIRE(queue.push(1));
    REQUIRE(queue.push(2));
    REQUIRE(queue.push(3));
    CHECK(queue.getFreeSpace() == 0U);
    CHECK_FALSE(queue.push(4));

    CHECK(queue.pop() == 1);
    CHECK(queue.pop() == 2);
    CHECK(queue.pop() == 3);
    CHECK_FALSE(queue.pop().has_value());
}

TEST_CASE("Order holds across many wrap-arounds", "[queue]")
{
    spsc::Queue<int> queue{ 3 };
    int nextIn{ 0 };
    int nextOut{ 0 };

    for (int round{ 0 }; round < 100; ++round)
    {
        const int count{ 1 + (round % 3) };
        for (int i{ 0 }; i < count; ++i)
            REQUIRE(queue.push(nextIn++));
        for (int i{ 0 }; i < count; ++i)
            REQUIRE(queue.pop() == nextOut++);
    }
    CHECK(queue.getNumReady() == 0U);
}

TEST_CASE("drain visits every ready item oldest first, across the wrap point", "[queue]")
{
    spsc::Queue<int> queue{ 4 };

    REQUIRE(queue.push(0));
    REQUIRE(queue.push(1));
    REQUIRE(queue.push(2));
    REQUIRE(queue.pop() == 0);
    REQUIRE(queue.pop() == 1);
    for (int i{ 3 }; i < 6; ++i)
        REQUIRE(queue.push(i));

    std::vector<int> seen;
    CHECK(queue.drain([&](int value) { seen.push_back(value); }) == 4U);
    CHECK(seen == std::vector{ 2, 3, 4, 5 });
    CHECK(queue.getNumReady() == 0U);
    CHECK(queue.getFreeSpace() == 4U);
}

TEST_CASE("drain on an empty queue does nothing", "[queue]")
{
    spsc::Queue<int> queue{ 2 };
    int calls{ 0 };

    CHECK(queue.drain([&](int) { ++calls; }) == 0U);
    CHECK(calls == 0);
}

TEST_CASE("Aggregate events keep their fields", "[queue]")
{
    spsc::Queue<Event> queue{ 2 };

    REQUIRE(queue.push({ .note = 60, .targetTimeMs = 1234.5 }));
    const auto event{ queue.pop().value_or(Event{}) };

    CHECK(event.note == 60);
    CHECK(event.targetTimeMs == 1234.5);
}

TEST_CASE("Move-only types can be queued", "[queue]")
{
    spsc::Queue<std::unique_ptr<int>> queue{ 2 };

    REQUIRE(queue.push(std::make_unique<int>(7)));
    REQUIRE(queue.push(std::make_unique<int>(8)));

    const auto first{ queue.pop().value_or(nullptr) };
    REQUIRE(first != nullptr);
    CHECK(*first == 7);

    int drained{ 0 };
    queue.drain([&](std::unique_ptr<int> value) { drained = *value; });
    CHECK(drained == 8);
}

TEST_CASE("If drain's consumer throws, later items stay queued", "[queue]")
{
    spsc::Queue<int> queue{ 4 };
    for (int i{ 0 }; i < 4; ++i)
        REQUIRE(queue.push(i));

    std::vector<int> seen;
    CHECK_THROWS_AS(queue.drain([&](int value) {
        seen.push_back(value);
        if (value == 1)
            throw std::runtime_error{ "stop" };
    }),
        std::runtime_error);

    CHECK(seen == std::vector{ 0, 1 });
    CHECK(queue.getNumReady() == 2U);
    CHECK(queue.pop() == 2);
    CHECK(queue.pop() == 3);
}
