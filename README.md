# spsc

Header-only C++20 helpers for passing data from the audio thread to another thread without locks or allocation. No dependencies.

- `spsc::Queue<T>` (`<spsc/Queue.h>`): a bounded single-producer single-consumer ring buffer. For events, where every item matters.
- `spsc::TripleBuffer<T>` (`<spsc/TripleBuffer.h>`): a wait-free "latest value" buffer. For state, such as a playhead, where only the newest value matters.

## Adding it

CMake, with `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(spsc
    GIT_REPOSITORY https://github.com/claude-coder-collab/spsc.git
    GIT_TAG v0.2.0
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(spsc)

target_link_libraries(MyPlugin PRIVATE spsc::spsc)
```

Or from a local copy: `add_subdirectory(spsc)` and then link to `spsc::spsc` as above. Tests are only built when spsc is the top-level project.

Otherwise add `include/` to the header search paths, or copy the header you need.

## Queue

```cpp
struct NoteEvent { int note{ 0 }; double targetTimeMs{ 0.0 }; };

spsc::Queue<NoteEvent> events{ 256 };

// Audio thread (producer)
if (!events.push({ .note = 60, .targetTimeMs = when }))
    ++droppedEvents;

// Message thread (consumer), e.g. from a Timer or VBlankAttachment
events.drain([&](NoteEvent e) { schedule(e); });
// or: while (auto e{ events.pop() }) schedule(*e);
```

- `push` returns `false` when full; nothing is overwritten.
- Element types must be default-constructible and nothrow-movable.

## TripleBuffer

```cpp
struct Playhead { bool playing{ false }; double ppq{ 0.0 }; double timeMs{ 0.0 }; };

spsc::TripleBuffer<Playhead> playhead;

// Audio thread (writer)
playhead.write({ .playing = info.getIsPlaying(), .ppq = ppq, .timeMs = Time::getMillisecondCounterHiRes() });

// Message thread (reader)
if (playhead.hasNewData())
    repaint();
const Playhead& p{ playhead.read() };   // valid until the next read()
```

- Always returns a complete value, the newest one published. Values the reader skipped are lost.
- Before the first write, `read()` returns the constructor's value (`T{}` by default).
- Element types must be copy-constructible and nothrow-move-assignable.

## Both

- One thread at a time per side. A side may move between threads (as hosts do with `processBlock`) as long as calls never overlap.
- Nothing allocates after construction unless the element type's move assignment does, so use trivially copyable types on the audio thread.
- Real-time-safe members are marked `SPSC_NONBLOCKING`, which is `[[clang::nonblocking]]` on Clang 20+ and empty elsewhere. Under RealtimeSanitizer (`-fsanitize=realtime`) they are checked even when called from non-real-time code, and with `-Wfunction-effects` Clang verifies them at compile time for your element type. `Queue::drain` isn't marked, because it runs your callback.

## Building the tests

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
```

Presets `asan`, `tsan`, `rtsan` and `tidy` run the sanitizers and clang-tidy. `rtsan` needs Clang 20+ as `clang++` on `PATH` (Apple's clang lacks RealtimeSanitizer; Homebrew LLVM works). `tools/check.py` runs everything (clang-format and clang-tidy must be on `PATH`).

## License

MIT — see [LICENSE](LICENSE).
