// CrashLog.h - an exception nothing caught ends the program through std::terminate, whose abort() says nothing (on XP the crash
// dialog only names abort); logTerminate writes the exception's message to the log (stderr) first. MSVC keeps the terminate handler
// per thread: each thread that may throw calls std::set_terminate(engine::logTerminate) itself.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <new>

namespace engine {

// The new handler: an allocation that fails is logged before std::bad_alloc is thrown (a 32-bit process runs out of address space).
inline void logOutOfMemory() {
    std::fprintf(stderr, "fatal: out of memory (an allocation failed)\n");
    std::fflush(stderr);
    std::set_new_handler(nullptr);    // the retried allocation throws std::bad_alloc
}

[[noreturn]] inline void logTerminate() {
    try {
        if (std::exception_ptr e = std::current_exception()) std::rethrow_exception(e);
        std::fprintf(stderr, "fatal: std::terminate without an exception\n");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: uncaught exception: %s\n", e.what());
    } catch (...) {
        std::fprintf(stderr, "fatal: uncaught exception of an unknown type\n");
    }
    std::fflush(stderr);
    std::abort();
}

}  // namespace engine
