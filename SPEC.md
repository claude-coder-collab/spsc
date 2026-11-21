# Specification

## Scope

A header-only CMake library with no dependencies beyond the C++20 standard library, providing:

- `spsc::Queue<T>`, a bounded single-producer single-consumer ring buffer.
- `spsc::TripleBuffer<T>`, a wait-free single-writer single-reader latest-value buffer.

## Layout

- `include/spsc/Queue.h`, `include/spsc/TripleBuffer.h` — the library.
- `CMakeLists.txt` — target `spsc` / alias `spsc::spsc` (INTERFACE, include directory `include/`, `cxx_std_20`). Tests built when top level (`SPSC_BUILD_TESTS`).
- `cmake/SpscOptions.cmake` — `spsc_configure_target` (strict warnings, optional `-Werror`, sanitizers, clang-tidy) and `spsc_enable_sanitizers`.
- `tests/` — Catch2 v3.16.1 tests; `tests/tools/` — pytest for `tools/check.py`.
- `tools/check.py` — runs pytest, clang-format check, and configure/build/test for presets `dev`, `asan`, `tsan`, `rtsan`, `tidy`; deletes sanitizer build trees afterwards unless `--keep-builds`.

## CMake

- Options: `SPSC_BUILD_TESTS` (default: top level), `SPSC_WARNINGS_AS_ERRORS`, `SPSC_CLANG_TIDY`, `SPSC_SANITIZE` (comma-separated `address`, `undefined`, `thread`).
- When top level: C++26 (C++23 on MSVC), Ninja Multi-Config presets `dev`, `asan`, `tsan`, `rtsan`, `tidy`, `ci`. `rtsan` sets `CMAKE_CXX_COMPILER=clang++` (must resolve to Clang 20+ with the RealtimeSanitizer runtime), `SPSC_SANITIZE=realtime` and warnings as errors; its test preset sets `RTSAN_OPTIONS=halt_on_error=true`.

## Real-time annotation

Each header defines `SPSC_NONBLOCKING` unless it is already defined: `[[clang::nonblocking]]` when `__has_cpp_attribute(clang::nonblocking)`, otherwise empty. It is placed after `noexcept` on:

- `Queue`: `push`, `pop`, `getCapacity`, `getNumReady`, `getFreeSpace`, private `advance`.
- `TripleBuffer`: `write`, `read`, `hasNewData`, private `slot`.

`Queue::drain` is deliberately unmarked because it invokes user code; it is checked whenever its caller is in a real-time context. The conditional form `nonblocking(expr)` is not used, because `nonblocking(false)` means `blocking`, which RealtimeSanitizer reports.

## Style

Variables and members are brace-initialised (`int count{ 0 };`), so narrowing is a compile error. The exception is constructing a `std::vector` with a size, which needs parentheses.

## `spsc::Queue<T>`

Element concept `spsc::QueueElement<T>`: `std::default_initializable<T>`, nothrow move-constructible, nothrow move-assignable.

State: `std::vector<T> slots` of `capacity + 1` default-constructed elements (one slot always stays empty so that full and empty differ); `std::atomic<std::size_t> readPosition` (consumer-owned, index of the oldest item) and `writePosition` (producer-owned, index of the next free slot), both 0 initially. Empty when equal; full when advancing `writePosition` would reach `readPosition`. Not copyable or movable.

| Member | Side | Behaviour |
|---|---|---|
| `explicit Queue(std::size_t capacity)` | — | Throws `std::invalid_argument` for 0 or `SIZE_MAX`. |
| `bool push(T value) noexcept` | producer | Loads own position relaxed, `readPosition` acquire; if full returns `false`. Otherwise move-assigns into the slot and stores the advanced `writePosition` with release. `[[nodiscard]]`. |
| `std::optional<T> pop() noexcept` | consumer | Loads own position relaxed, `writePosition` acquire; if empty `std::nullopt`. Otherwise moves the slot out, then stores the advanced `readPosition` with release. `[[nodiscard]]`. |
| `std::size_t drain(Consume consume)` | consumer | Snapshots `writePosition` (acquire) and invokes `consume(T&&)` on each item up to it, oldest first. A scope guard stores `readPosition` (release) once on exit. The position is advanced before each call, so if `consume` throws, items up to and including the throwing one are removed and later ones stay. Returns the count. `noexcept` iff `consume` is nothrow-invocable. `Consume` is taken by value and must satisfy `std::invocable<T&&>`. |
| `std::size_t getCapacity() const` | any | `slots.size() - 1`. |
| `std::size_t getNumReady() const` | any | Acquire loads of both positions; distance with wrap. Exact on the consumer, lower bound elsewhere. |
| `std::size_t getFreeSpace() const` | any | `getCapacity() - getNumReady()`. Exact on the producer, lower bound elsewhere. |

Threading contract: at most one thread at a time on each side. Successive calls on one side may be on different threads if they do not overlap and are ordered by synchronisation (happens-before).

## `spsc::TripleBuffer<T>`

Element concept `spsc::TripleBufferElement<T>`: `std::copy_constructible<T>`, nothrow move-assignable.

State: `std::array<T, 3> slots`; `std::atomic<unsigned> middle` (bits 0–1: index of the middle slot; bit 2: fresh flag; initially 1, not fresh); writer-private `writeIndex` (initially 0); reader-private `readIndex` (initially 2). Invariant: `writeIndex`, `readIndex` and `middle & 3` are always a permutation of {0, 1, 2}. Static-asserts `std::atomic<unsigned>` is always lock-free. Not copyable or movable.

| Member | Side | Behaviour |
|---|---|---|
| `explicit TripleBuffer(const T& initial = T{})` | — | All three slots copy-constructed from `initial`. The default argument is only instantiated when used, so non-default-constructible `T` works with an explicit initial value. |
| `void write(T value) noexcept` | writer | Move-assigns into `slots[writeIndex]`, then `writeIndex = middle.exchange(writeIndex \| fresh, acq_rel) & 3`. |
| `const T& read() noexcept` | reader | If `hasNewData()`, `readIndex = middle.exchange(readIndex, acq_rel) & 3` (clearing fresh). Returns `slots[readIndex]`; the reference and value stay valid until the next `read`. `[[nodiscard]]`. |
| `bool hasNewData() const noexcept` | reader | Fresh bit of a relaxed load of `middle`. |

Ordering: the writer's `acq_rel` exchange releases its slot write and acquires the reader's release of the slot it receives; the reader's exchange does the converse. Neither side blocks, spins or retries. Threading contract as for `Queue`.

## Tests

- Queue, single-threaded: initial state, zero capacity throws, FIFO order, full queue rejects without change, order across wrap-around, `drain` across the wrap point, on empty, and when the consumer throws; aggregate element; move-only element (`std::unique_ptr`).
- Queue, threaded: 200 000 `int`s through a 64-slot queue, consumed via `pop` and via `drain`, checked in order; producer hopping across 50 successive non-overlapping threads into a 16-slot queue.
- Triple buffer, single-threaded: initial value (default and seeded), latest write wins, a held reference is unchanged by later writes, owning element type (`std::shared_ptr`).
- Triple buffer, threaded: 500 000 writes of a 24-byte struct, the reader checking each snapshot is internally consistent and non-decreasing and ends on the last write; 100 000 `long long` writes, non-decreasing; writer hopping across 50 successive threads.
- Real-time (`tests/RealtimeTests.cpp`, compiled with `-Wfunction-effects` on Clang): `noexcept SPSC_NONBLOCKING` functions simulating a block on each side (push, getters and `write`; `pop`, `drain` with a nonblocking callback, `hasNewData`, `read` and getters), with trivially copyable `NoteEvent` and `Playhead`. One single-threaded test, one with a real-time producer thread, one with a real-time consumer thread.
- RTSan canary (only when `SPSC_SANITIZE` contains `realtime`): `tests/RealtimeCanary.cpp` writes 100-character `std::string`s into a `TripleBuffer` so that `write`'s move assignment frees an old buffer; the ctest passes only if the output contains `RealtimeSanitizer: unsafe-library-call` (run with `abort_on_error=false`, since an abort counts as a failure). It proves the sanitizer is active.
- Verified by injecting a `std::vector` allocation into `Queue::push`: `-Wfunction-effects` warns (an error in the `rtsan` preset) and RTSan aborts every test that pushes.
- All threaded tests run under TSan in the `tsan` preset. TSan does not report races on the struct payloads when ordering is broken, so each structure has a scalar-payload threaded test. Verified by weakening every ordering to `relaxed`: TSan then reports a data race for both structures.

## CI

`.github/workflows/ci.yml`: on pull requests and manual dispatch; Linux (GCC 14), Windows (MSVC), macOS (Clang); `ci` preset (warnings as errors), build and ctest.
