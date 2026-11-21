#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#ifndef SPSC_NONBLOCKING
    #if __has_cpp_attribute(clang::nonblocking)
        /** Marks a function as safe to call on a real-time thread. Expands to [[clang::nonblocking]] where
            supported, so RealtimeSanitizer checks the function at run time and -Wfunction-effects verifies it
            at compile time; empty elsewhere. Define it before including to override. */
        #define SPSC_NONBLOCKING [[clang::nonblocking]]
    #else
        #define SPSC_NONBLOCKING
    #endif
#endif

namespace spsc
{

/** Types that can be stored in a Queue.

    Slots are default-constructed up front and then move-assigned, so a push or pop
    never allocates unless T's move assignment does. For real-time use, prefer
    trivially copyable types.
*/
template <typename T>
concept QueueElement = std::default_initializable<T> && std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>;

/** A bounded, lock-free, wait-free single-producer single-consumer ring buffer.

    The producer side (push, getFreeSpace) and the consumer side (pop, drain,
    getNumReady) may each be used by at most one thread at a time. Successive calls on
    one side may come from different threads, provided they never overlap and are
    ordered by some synchronisation, as when an audio host moves processBlock between
    its worker threads.

    All memory is allocated in the constructor. Functions marked SPSC_NONBLOCKING are safe on
    a real-time thread when T is trivially copyable.
*/
template <QueueElement T>
class Queue
{
public:
    using value_type = T;

    /** Creates a queue that holds up to @p capacity items.
        @throws std::invalid_argument if @p capacity is zero or the maximum std::size_t.
    */
    explicit Queue(std::size_t capacity) :
        slots(slotCount(capacity))
    {
    }

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;
    Queue(Queue&&) = delete;
    Queue& operator=(Queue&&) = delete;
    ~Queue() = default;

    /** Producer: appends @p value. Returns false, leaving the queue unchanged, if it is full. */
    [[nodiscard]] bool push(T value) noexcept SPSC_NONBLOCKING
    {
        const std::size_t tail{ writePosition.load(std::memory_order_relaxed) };
        const std::size_t next{ advance(tail) };
        if (next == readPosition.load(std::memory_order_acquire))
            return false;
        slots[tail] = std::move(value);
        writePosition.store(next, std::memory_order_release);
        return true;
    }

    /** Consumer: removes and returns the oldest item, or std::nullopt if the queue is empty. */
    [[nodiscard]] std::optional<T> pop() noexcept SPSC_NONBLOCKING
    {
        const std::size_t head{ readPosition.load(std::memory_order_relaxed) };
        if (head == writePosition.load(std::memory_order_acquire))
            return std::nullopt;
        std::optional<T> value{ std::move(slots[head]) };
        readPosition.store(advance(head), std::memory_order_release);
        return value;
    }

    /** Consumer: passes every item that was ready when the call began to @p consume, oldest
        first, and returns how many there were.

        The slots are handed back to the producer together once the batch is done. If
        @p consume throws, the item it threw on and those before it are removed; later items
        stay queued.

        Not marked SPSC_NONBLOCKING because it runs @p consume; called from a real-time context
        it is checked like any other code.
    */
    template <std::invocable<T&&> Consume>
    std::size_t drain(Consume consume) noexcept(std::is_nothrow_invocable_v<Consume&, T&&>)
    {
        std::size_t head{ readPosition.load(std::memory_order_relaxed) };
        const std::size_t tail{ writePosition.load(std::memory_order_acquire) };
        const ReleaseOnExit release{ readPosition, head };
        std::size_t count{ 0 };
        while (head != tail)
        {
            T& item{ slots[head] };
            head = advance(head);
            ++count;
            std::invoke(consume, std::move(item));
        }
        return count;
    }

    /** The number of items the queue can hold. */
    [[nodiscard]] std::size_t getCapacity() const noexcept SPSC_NONBLOCKING { return slots.size() - 1; }

    /** The number of items ready to pop. Exact on the consumer thread, a lower bound elsewhere. */
    [[nodiscard]] std::size_t getNumReady() const noexcept SPSC_NONBLOCKING
    {
        const std::size_t head{ readPosition.load(std::memory_order_acquire) };
        const std::size_t tail{ writePosition.load(std::memory_order_acquire) };
        return tail >= head ? tail - head : slots.size() - head + tail;
    }

    /** The number of items that can be pushed. Exact on the producer thread, a lower bound elsewhere. */
    [[nodiscard]] std::size_t getFreeSpace() const noexcept SPSC_NONBLOCKING { return getCapacity() - getNumReady(); }

private:
    struct ReleaseOnExit
    {
        std::atomic<std::size_t>& position;
        const std::size_t& value;

        ReleaseOnExit(std::atomic<std::size_t>& positionToStore, const std::size_t& valueToStore) noexcept :
            position{ positionToStore },
            value{ valueToStore }
        {
        }

        ReleaseOnExit(const ReleaseOnExit&) = delete;
        ReleaseOnExit& operator=(const ReleaseOnExit&) = delete;
        ReleaseOnExit(ReleaseOnExit&&) = delete;
        ReleaseOnExit& operator=(ReleaseOnExit&&) = delete;
        ~ReleaseOnExit() { position.store(value, std::memory_order_release); }
    };

    static std::size_t slotCount(std::size_t capacity)
    {
        if (capacity == 0 || capacity == std::numeric_limits<std::size_t>::max())
            throw std::invalid_argument{ "spsc::Queue capacity must be positive" };
        return capacity + 1;
    }

    [[nodiscard]] std::size_t advance(std::size_t position) const noexcept SPSC_NONBLOCKING
    {
        const std::size_t next{ position + 1 };
        return next == slots.size() ? 0 : next;
    }

    std::vector<T> slots;
    std::atomic<std::size_t> readPosition{ 0 };
    std::atomic<std::size_t> writePosition{ 0 };
};

}
