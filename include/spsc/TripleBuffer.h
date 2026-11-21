#pragma once

#include <array>
#include <atomic>
#include <concepts>
#include <type_traits>
#include <utility>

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

/** Types that can be stored in a TripleBuffer. */
template <typename T>
concept TripleBufferElement = std::copy_constructible<T> && std::is_nothrow_move_assignable_v<T>;

/** A wait-free single-writer single-reader "latest value" buffer.

    The writer publishes complete values; the reader always sees the most recently
    published complete value, never a partially written one. Values the reader never
    looked at are overwritten, so this suits state (such as a playhead position) rather
    than events.

    Neither side ever blocks, spins or retries, and nothing allocates after construction
    provided T's move assignment does not. The write side (write) and the read side
    (read, hasNewData) may each be used by at most one thread at a time; successive calls
    on one side may come from different threads if they never overlap and are ordered by
    some synchronisation. Functions marked SPSC_NONBLOCKING are safe on a real-time thread
    when T is trivially copyable.
*/
template <TripleBufferElement T>
class TripleBuffer
{
public:
    using value_type = T;

    /** Creates a buffer whose reader sees @p initial until the first write. */
    explicit TripleBuffer(const T& initial = T{}) :
        slots{ initial, initial, initial }
    {
    }

    TripleBuffer(const TripleBuffer&) = delete;
    TripleBuffer& operator=(const TripleBuffer&) = delete;
    TripleBuffer(TripleBuffer&&) = delete;
    TripleBuffer& operator=(TripleBuffer&&) = delete;
    ~TripleBuffer() = default;

    /** Writer: publishes @p value, replacing any value the reader has not yet taken. */
    void write(T value) noexcept SPSC_NONBLOCKING
    {
        slot(writeIndex) = std::move(value);
        writeIndex = middle.exchange(writeIndex | freshBit, std::memory_order_acq_rel) & indexMask;
    }

    /** Reader: returns the most recently published value.

        The reference stays valid, and its value unchanged, until the next call to read on
        the reader side.
    */
    [[nodiscard]] const T& read() noexcept SPSC_NONBLOCKING
    {
        if (hasNewData())
            readIndex = middle.exchange(readIndex, std::memory_order_acq_rel) & indexMask;
        return slot(readIndex);
    }

    /** Reader: true if a value has been published since the last read. */
    [[nodiscard]] bool hasNewData() const noexcept SPSC_NONBLOCKING
    {
        return (middle.load(std::memory_order_relaxed) & freshBit) != 0;
    }

private:
    T& slot(unsigned index) noexcept SPSC_NONBLOCKING { return slots[index]; } // NOLINT(cppcoreguidelines-pro-bounds-constant-array-index)

    static constexpr unsigned indexMask{ 0b011U };
    static constexpr unsigned freshBit{ 0b100U };
    static_assert(std::atomic<unsigned>::is_always_lock_free);

    std::array<T, 3> slots;
    std::atomic<unsigned> middle{ 1 };
    unsigned writeIndex{ 0 };
    unsigned readIndex{ 2 };
};

}
