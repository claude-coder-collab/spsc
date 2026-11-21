#include <spsc/Queue.h>
#include <spsc/TripleBuffer.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstddef>
#include <thread>

namespace
{

struct NoteEvent
{
    int note{ 0 };
    double targetTimeMs{ 0.0 };
};

struct Playhead
{
    long long block{ 0 };
    double ppq{ 0.0 };
    bool playing{ false };
};

constexpr int eventsPerBlock{ 8 };
constexpr long long blocks{ 2'000 };

std::size_t produceBlock(spsc::Queue<NoteEvent>& events, spsc::TripleBuffer<Playhead>& playhead, long long block) noexcept SPSC_NONBLOCKING
{
    std::size_t dropped{ 0 };
    for (int i{ 0 }; i < eventsPerBlock; ++i)
        if (!events.push({ .note = i, .targetTimeMs = static_cast<double>(block) }))
            ++dropped;
    playhead.write({ .block = block, .ppq = static_cast<double>(block) * 0.5, .playing = true });
    return dropped + (events.getFreeSpace() > events.getCapacity() ? 1U : 0U);
}

long long consumeBlock(spsc::Queue<NoteEvent>& events, spsc::TripleBuffer<Playhead>& playhead) noexcept SPSC_NONBLOCKING
{
    long long notes{ 0 };
    while (const auto event{ events.pop() })
        notes += event->note;
    notes += static_cast<long long>(events.drain([&](NoteEvent event) noexcept SPSC_NONBLOCKING { notes += event.note; }));
    if (playhead.hasNewData())
        notes += playhead.read().playing ? 0 : 1;
    return notes + static_cast<long long>(events.getNumReady());
}

}

TEST_CASE("Every real-time entry point runs cleanly in a real-time context", "[realtime]")
{
    spsc::Queue<NoteEvent> events{ 64 };
    spsc::TripleBuffer<Playhead> playhead;

    for (long long block{ 1 }; block <= 100; ++block)
    {
        CHECK(produceBlock(events, playhead, block) == 0U);
        CHECK(consumeBlock(events, playhead) == 28);
    }
    CHECK(playhead.read().block == 100);
}

TEST_CASE("A real-time producer feeds a non-real-time consumer", "[realtime][threads]")
{
    spsc::Queue<NoteEvent> events{ 1024 };
    spsc::TripleBuffer<Playhead> playhead;
    std::atomic<bool> audioDone{ false };

    std::thread audio{ [&] {
        for (long long block{ 1 }; block <= blocks; ++block)
            static_cast<void>(produceBlock(events, playhead, block));
        audioDone.store(true, std::memory_order_release);
    } };

    std::size_t received{ 0 };
    while (!audioDone.load(std::memory_order_acquire) || events.getNumReady() > 0)
    {
        received += events.drain([](NoteEvent) {});
        static_cast<void>(playhead.read());
        std::this_thread::yield();
    }
    audio.join();

    CHECK(received > 0U);
    CHECK(playhead.read().block == blocks);
}

TEST_CASE("A non-real-time producer feeds a real-time consumer", "[realtime][threads]")
{
    spsc::Queue<NoteEvent> events{ 1024 };
    spsc::TripleBuffer<Playhead> playhead;
    std::atomic<bool> producerDone{ false };

    std::thread producer{ [&] {
        for (int i{ 0 }; i < 20'000; ++i)
        {
            while (!events.push({ .note = 1, .targetTimeMs = 0.0 }))
                std::this_thread::yield();
            playhead.write({ .block = i, .ppq = 0.0, .playing = true });
        }
        producerDone.store(true, std::memory_order_release);
    } };

    long long notes{ 0 };
    while (!producerDone.load(std::memory_order_acquire) || events.getNumReady() > 0)
        notes += consumeBlock(events, playhead);
    producer.join();

    CHECK(notes >= 20'000);
}
