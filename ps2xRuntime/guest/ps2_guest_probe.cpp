// Built with the resident set of game code, by the same compiler and flags (clang in a game DLL or clang static
// build, MSVC in the MSVC static build). --selftest calls it to check that a C++ exception thrown by the host can
// unwind through a frame of game code into the host's catch: the runtime does that (a syscall in a delay slot throws
// std::runtime_error; eeWaitVSyncTicks never returns). The frame keeps a value live across the call so the compiler
// must give it a real stack frame and unwind data.
#include "ps2_guest_abi.h"

#if defined(PS2_GUEST_DLL)
#define PS2_GUEST_PROBE_EXPORT extern "C" __declspec(dllexport)
#else
#define PS2_GUEST_PROBE_EXPORT extern "C"
#endif

PS2_GUEST_PROBE_EXPORT int32_t k2_guest_probe(void (*hostCallback)(void *), void *arg, int32_t value)
{
    volatile int32_t live = value;
    hostCallback(arg);
    return live + 1;
}
