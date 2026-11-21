#include <spsc/TripleBuffer.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace
{

struct Snapshot
{
    long long sequence{ 0 };
    long long negated{ 0 };
    double ppq{ 0.0 };
};

}

TEST_CASE("Before any write the reader sees the initial value", "[triple]")
{
    spsc::TripleBuffer<int> defaulted;
    CHECK_FALSE(defaulted.hasNewData());
    CHECK(defaulted.read() == 0);

    spsc::TripleBuffer<std::string> seeded{ "idle" };
    CHECK(seeded.read() == "idle");
}

TEST_CASE("The reader sees the latest write and drops older ones", "[triple]")
{
    spsc::TripleBuffer<int> buffer;

    buffer.write(1);
    CHECK(buffer.hasNewData());
    CHECK(buffer.read() == 1);
    CHECK_FALSE(buffer.hasNewData());

    buffer.write(2);
    buffer.write(3);
    buffer.write(4);
    CHECK(buffer.read() == 4);
    CHECK(buffer.read() == 4);
}

TEST_CASE("A value being read is not disturbed by later writes", "[triple]")
{
    spsc::TripleBuffer<std::string> buffer;
    buffer.write("first");
    const std::string& held{ buffer.read() };

    for (int i{ 0 }; i < 10; ++i)
        buffer.write("later " + std::to_string(i));

    CHECK(held == "first");
    CHECK(buffer.read() == "later 9");
}

TEST_CASE("Values are moved in, so move-assignable owning types work", "[triple]")
{
    spsc::TripleBuffer<std::shared_ptr<int>> buffer;

    const auto value{ std::make_shared<int>(5) };
    buffer.write(value);
    REQUIRE(buffer.read() != nullptr);
    CHECK(*buffer.read() == 5);
}

TEST_CASE("A concurrent reader only ever sees complete, non-decreasing snapshots", "[triple][threads]")
{
    constexpr long long writes{ 500'000 };
    spsc::TripleBuffer<Snapshot> buffer;
    std::atomic<bool> writerDone{ false };

    std::thread writer{ [&] {
        for (long long i{ 1 }; i <= writes; ++i)
            buffer.write({ .sequence = i, .negated = -i, .ppq = static_cast<double>(i) * 0.25 });
        writerDone.store(true, std::memory_order_release);
    } };

    bool consistent{ true };
    bool monotonic{ true };
    long long last{ 0 };
    long long distinct{ 0 };
    const auto check{ [&] {
        const auto& snapshot{ buffer.read() };
        consistent = consistent && snapshot.negated == -snapshot.sequence
            && snapshot.ppq == static_cast<double>(snapshot.sequence) * 0.25;
        monotonic = monotonic && snapshot.sequence >= last;
        distinct += snapshot.sequence != last ? 1 : 0;
        last = snapshot.sequence;
    } };
    while (!writerDone.load(std::memory_order_acquire))
        check();
    writer.join();
    check();

    CHECK(consistent);
    CHECK(monotonic);
    CHECK(last == writes);
    CHECK(distinct > 1);
}

TEST_CASE("A concurrent reader of a scalar sees non-decreasing values", "[triple][threads]")
{
    constexpr long long writes{ 100'000 };
    spsc::TripleBuffer<long long> buffer;

    std::thread writer{ [&] {
        for (long long i{ 1 }; i <= writes; ++i)
            buffer.write(i);
    } };

    bool monotonic{ true };
    long long last{ 0 };
    while (last < writes)
    {
        const long long value{ buffer.read() };
        monotonic = monotonic && value >= last;
        last = value;
    }
    writer.join();

    CHECK(monotonic);
}

TEST_CASE("The writer may move between threads that never overlap", "[triple][threads]")
{
    constexpr int handOffs{ 50 };
    constexpr long long perThread{ 2'000 };
    spsc::TripleBuffer<Snapshot> buffer;
    std::atomic<bool> writerDone{ false };

    std::thread host{ [&] {
        for (int block{ 0 }; block < handOffs; ++block)
        {
            std::thread worker{ [&buffer, block] {
                for (long long i{ 1 }; i <= perThread; ++i)
                {
                    const long long sequence{ (block * perThread) + i };
                    buffer.write({ .sequence = sequence, .negated = -sequence, .ppq = 0.0 });
                }
            } };
            worker.join();
        }
        writerDone.store(true, std::memory_order_release);
    } };

    bool consistent{ true };
    long long last{ 0 };
    while (!writerDone.load(std::memory_order_acquire))
    {
        const auto& snapshot{ buffer.read() };
        consistent = consistent && snapshot.negated == -snapshot.sequence && snapshot.sequence >= last;
        last = snapshot.sequence;
    }
    host.join();

    CHECK(consistent);
    CHECK(buffer.read().sequence == handOffs * perThread);
}
