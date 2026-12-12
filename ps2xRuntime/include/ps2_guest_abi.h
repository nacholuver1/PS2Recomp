// The one header generated (guest) game code includes when ps2_recomp runs with guest_abi = true.
//
// Freestanding, like ps2_guest_context.h: game code built on the player's PC by clang into a DLL has no C or C++
// library. Everything the generated text names is provided here:
//   - PS2Runtime: a facade (ps2guest::Runtime). Generated functions receive the host's real PS2Runtime* as an opaque
//     pointer; the facade's members forward it, with their arguments, to the host functions in Ps2HostApi. The facade
//     has no data and is never dereferenced.
//   - the macros (ps2_runtime_macros.h), shared with the host;
//   - PS2_CALL_SYSCALL / PS2_CALL_STUB / PS2_CALL_TODO: host functions by index (ps2_call_list.h order);
//   - PS2_GUEST_REGISTER: the set's register function (k2_register in a DLL).
// The host must never include this header (it has the real PS2Runtime): each header refuses the other.
#ifndef PS2_GUEST_ABI_H
#define PS2_GUEST_ABI_H

#ifdef PS2_RUNTIME_H
#error "ps2_guest_abi.h is for generated game code only; host code includes ps2_runtime.h"
#endif

#include "ps2_guest_context.h"

// The host functions, copied from the Ps2HostApi the host passed to a register function (one copy per DLL; in a
// static build one for all sets). Written before any guest code of the set runs, then only read.
// Zero-initialised: no dynamic initialisation, so a DLL needs no C runtime start-up.
inline Ps2HostApi g_ps2GuestHost;

namespace ps2guest
{
    // Host functions by index into the host's arrays, which are built from the same lists (ps2_guest_host.cpp).
    // The stub list names some functions twice; like the recompiler's name lookup, the first entry wins.
    inline constexpr const char *kSyscallNames[] = {
#define PS2G_NAME(name) #name,
        PS2_SYSCALL_LIST(PS2G_NAME)
#undef PS2G_NAME
    };
    inline constexpr const char *kStubNames[] = {
#define PS2G_NAME(name) #name,
        PS2_STUB_LIST(PS2G_NAME)
#undef PS2G_NAME
    };
    static_assert(sizeof(kSyscallNames) / sizeof(kSyscallNames[0]) == ps2g_syscallCount(), "syscall list");
    static_assert(sizeof(kStubNames) / sizeof(kStubNames[0]) == ps2g_stubCount(), "stub list");

    constexpr bool nameEquals(const char *a, const char *b)
    {
        while (*a && *a == *b)
            ++a, ++b;
        return *a == *b;
    }
    template <size_t N>
    constexpr uint32_t indexOf(const char *const (&names)[N], const char *name)
    {
        for (uint32_t i = 0; i < N; ++i)
            if (nameEquals(names[i], name))
                return i;
        return 0xFFFFFFFFu;
    }
    // A template argument forces the lookup to happen at compile time; an unknown name fails the build.
    template <uint32_t I, uint32_t Count>
    struct CallIndex
    {
        static_assert(I < Count, "not a syscall or stub of ps2_call_list.h");
        static constexpr uint32_t value = I;
    };

    struct Runtime
    {
        enum class GuestBranchKind : uint32_t
        {
            DirectJump = PS2_GUEST_BRANCH_DIRECT_JUMP,
            DirectCall = PS2_GUEST_BRANCH_DIRECT_CALL,
            IndirectJump = PS2_GUEST_BRANCH_INDIRECT_JUMP,
            IndirectCall = PS2_GUEST_BRANCH_INDIRECT_CALL,
            Return = PS2_GUEST_BRANCH_RETURN,
        };

        using RecompiledFunction = void (*)(uint8_t *, R5900Context *, Runtime *);

        static inline bool isSpecialAddress(uint32_t addr) { return Ps2IsSpecialAddress(addr); }

        void *host() { return static_cast<void *>(this); }

        bool dispatchGuestBranch(uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc,
                                 uint32_t fallthroughPc, GuestBranchKind kind, const char *debugName)
        {
            return g_ps2GuestHost.dispatchGuestBranch(host(), rdram, ctx, targetPc, sourcePc, fallthroughPc,
                                                      static_cast<uint32_t>(kind), debugName);
        }

        bool eeCheckpointDue(uint32_t cycles = 32u) { return g_ps2GuestHost.eeCheckpointDue(host(), cycles); }

        uint8_t Load8(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr) { return g_ps2GuestHost.load8(host(), rdram, ctx, vaddr); }
        uint16_t Load16(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr) { return g_ps2GuestHost.load16(host(), rdram, ctx, vaddr); }
        uint32_t Load32(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr) { return g_ps2GuestHost.load32(host(), rdram, ctx, vaddr); }
        uint64_t Load64(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr) { return g_ps2GuestHost.load64(host(), rdram, ctx, vaddr); }
        __m128i Load128(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
        {
            alignas(16) uint8_t out[16];
            g_ps2GuestHost.load128(host(), rdram, ctx, vaddr, out);
            __m128i v;
            ps2g_memcpy(&v, out, sizeof(v));
            return v;
        }

        void Store8(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint8_t value) { g_ps2GuestHost.store8(host(), rdram, ctx, vaddr, value); }
        void Store16(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint16_t value) { g_ps2GuestHost.store16(host(), rdram, ctx, vaddr, value); }
        void Store32(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint32_t value) { g_ps2GuestHost.store32(host(), rdram, ctx, vaddr, value); }
        void Store64(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint64_t value) { g_ps2GuestHost.store64(host(), rdram, ctx, vaddr, value); }
        void Store128(uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, __m128i value)
        {
            alignas(16) uint8_t in[16];
            ps2g_memcpy(in, &value, sizeof(in));
            g_ps2GuestHost.store128(host(), rdram, ctx, vaddr, in);
        }

        void handleSyscall(uint8_t *rdram, R5900Context *ctx, uint32_t encodedSyscallId)
        {
            g_ps2GuestHost.handleSyscall(host(), rdram, ctx, encodedSyscallId);
        }
        void handleBreak(uint8_t *rdram, R5900Context *ctx) { g_ps2GuestHost.handleBreak(host(), rdram, ctx); }
        void SignalException(R5900Context *ctx, PS2Exception exception)
        {
            g_ps2GuestHost.signalException(host(), ctx, static_cast<uint32_t>(exception));
        }
        void executeVU0Microprogram(uint8_t *rdram, R5900Context *ctx, uint32_t address)
        {
            g_ps2GuestHost.executeVU0Microprogram(host(), rdram, ctx, address);
        }

        void callSyscall(uint32_t index, uint8_t *rdram, R5900Context *ctx)
        {
            g_ps2GuestHost.syscalls[index](rdram, ctx, host());
        }
        void callStub(uint32_t index, uint8_t *rdram, R5900Context *ctx)
        {
            g_ps2GuestHost.stubs[index](rdram, ctx, host());
        }
        void todoNamed(const char *name, uint8_t *rdram, R5900Context *ctx)
        {
            g_ps2GuestHost.todoNamed(name, rdram, ctx, host());
        }
    };

    // Called first by every register function: refuses a host built for another ABI, then keeps the host's table.
    static inline bool bind(const Ps2HostApi *api)
    {
        if (api == nullptr || api->size != sizeof(Ps2HostApi) || api->version != PS2_GUEST_ABI_VERSION ||
            api->contextSize != sizeof(R5900Context) || api->callListHash != ps2g_callListHash() ||
            api->syscallCount != ps2g_syscallCount() || api->stubCount != ps2g_stubCount())
            return false;
        g_ps2GuestHost = *api;
        return true;
    }
}

using PS2Runtime = ps2guest::Runtime;

#include "ps2_runtime_macros.h"

#define PS2_CALL_SYSCALL(name)                                                                                     \
    runtime->callSyscall(                                                                                          \
        ::ps2guest::CallIndex<::ps2guest::indexOf(::ps2guest::kSyscallNames, #name), ps2g_syscallCount()>::value, \
        rdram, ctx)
#define PS2_CALL_STUB(name)                                                                                        \
    runtime->callStub(::ps2guest::CallIndex<::ps2guest::indexOf(::ps2guest::kStubNames, #name), ps2g_stubCount()>::value, \
                      rdram, ctx)
#define PS2_CALL_TODO(nameLiteral) runtime->todoNamed(nameLiteral, rdram, ctx)

// Function entry logging is a host debug feature; game code built against this header has none.
#define PS_LOG_ENTRY(name) ((void)0)

// The set's register function: k2_register, exported, in a game DLL (-DPS2_GUEST_DLL); the set's own name in a
// static build, where all sets share one exe.
#if defined(PS2_GUEST_DLL)
#define PS2_GUEST_REGISTER(staticName) \
    extern "C" __declspec(dllexport) int32_t k2_register(const Ps2HostApi *api, Ps2GuestTable *table)
#else
#define PS2_GUEST_REGISTER(staticName) extern "C" int32_t staticName(const Ps2HostApi *api, Ps2GuestTable *table)
#endif

#endif // PS2_GUEST_ABI_H
