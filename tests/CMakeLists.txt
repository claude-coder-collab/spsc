include(FetchContent)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.16.1
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)
spsc_enable_sanitizers(Catch2)
spsc_enable_sanitizers(Catch2WithMain)

add_executable(spsc_tests QueueTests.cpp RealtimeTests.cpp ThreadingTests.cpp TripleBufferTests.cpp)
target_link_libraries(spsc_tests PRIVATE spsc::spsc Catch2::Catch2WithMain)
spsc_configure_target(spsc_tests)
catch_discover_tests(spsc_tests DISCOVERY_MODE PRE_TEST)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set_source_files_properties(RealtimeTests.cpp PROPERTIES COMPILE_OPTIONS "-Wfunction-effects")
endif()

if(SPSC_SANITIZE MATCHES "realtime")
    add_executable(spsc_rtsan_canary RealtimeCanary.cpp)
    target_link_libraries(spsc_rtsan_canary PRIVATE spsc::spsc)
    spsc_enable_sanitizers(spsc_rtsan_canary)
    add_test(NAME "RealtimeSanitizer reports a free inside write" COMMAND spsc_rtsan_canary)
    set_tests_properties("RealtimeSanitizer reports a free inside write" PROPERTIES
        PASS_REGULAR_EXPRESSION "RealtimeSanitizer: unsafe-library-call"
        ENVIRONMENT "RTSAN_OPTIONS=halt_on_error=true:abort_on_error=false")
endif()
