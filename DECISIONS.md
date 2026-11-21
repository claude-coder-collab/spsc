# Decisions

- **A plain SPSC queue rather than moodycamel / farbot / Gin.** Viper needs one audio-thread producer and one message-thread consumer. moodycamel's ConcurrentQueue is MPMC and can allocate; farbot and Gin add a dependency for no gain here.
- **Own ring buffer instead of wrapping `juce::AbstractFifo`** (0.2.0). AbstractFifo only supplied two atomic indices and the wrap arithmetic, used `int` sizes and sequentially consistent ordering, and made the library depend on JUCE. The ring buffer is about as long as the wrapper was, uses acquire/release, and leaves the library dependency-free.
- **Zero capacity throws** rather than asserting, since construction is not real-time and the check then holds in release builds too.
- **Fixed capacity, no resize or reset.** Neither is thread-safe, and real-time code should size the queue up front.
- **Full queue rejects rather than overwrites.** Overwriting the oldest item would need the producer to move the read index, which breaks SPSC ownership. Callers count drops.
- **Default-constructed slots plus move assignment** rather than raw storage with placement new. It keeps the code trivial; the cost is the `default_initializable` requirement.
- **`drain` releases the batch at once.** One index update per drain instead of one per item; the producer sees those slots as full until the drain finishes. If the consumer throws, the items already handed out are removed and the rest stay queued.
- **Own triple buffer rather than farbot's `RealtimeObject<realtimeMutatable>`.** farbot's version is a double buffer plus a writer-private copy: its reader takes a mutex and spins while the writer copies, `realtimeReplace` does not update the copy that the real-time `ScopedAccess` republishes, default construction leaves trivial `T` uninitialised, and `create()` does not compile (checked 2026-11-21). The textbook triple buffer is about 40 lines and wait-free on both sides.
- **The triple buffer seeds all slots with an initial value** so the reader never sees an indeterminate value before the first write.
- **No cache-line alignment in the triple buffer.** MSVC `/W4` warns (C4324) on alignment padding, which the `ci` preset makes an error, and false sharing is irrelevant at one write per audio block.
- **Scalar-payload threaded tests** exist because TSan did not flag broken ordering with struct payloads.
- **Brace initialisation throughout**, at the user's request, so narrowing is a compile error.
- **`SPSC_NONBLOCKING` applies unconditionally**, not as `nonblocking(std::is_trivially_copyable_v<T>)`: `nonblocking(false)` means `blocking`, which RTSan reports. With an owning `T` the functions really can free memory, so a diagnostic there is correct.
- **`Queue::drain` is not annotated** because it runs user code; RTSan checks it whenever the caller is real-time.
- **`-Wfunction-effects` only on `RealtimeTests.cpp`.** Other tests deliberately use owning types (`std::string`, `std::unique_ptr`), whose move assignment is correctly not inferred as nonblocking.
- **The RTSan canary test** exists because a sanitizer that silently isn't active passes every test.
