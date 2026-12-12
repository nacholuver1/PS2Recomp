// Host side of the guest ABI: the Ps2HostApi table and set registration (ps2_guest_host.h).
#include "ps2_guest_host.h"
#include "ps2_stubs.h"
#include "ps2_syscalls.h"

#include <algorithm>
#include <cstring>

static_assert(static_cast<uint32_t>(PS2Runtime::GuestBranchKind::DirectJump) == PS2_GUEST_BRANCH_DIRECT_JUMP &&
                  static_cast<uint32_t>(PS2Runtime::GuestBranchKind::DirectCall) == PS2_GUEST_BRANCH_DIRECT_CALL &&
                  static_cast<uint32_t>(PS2Runtime::GuestBranchKind::IndirectJump) == PS2_GUEST_BRANCH_INDIRECT_JUMP &&
                  static_cast<uint32_t>(PS2Runtime::GuestBranchKind::IndirectCall) == PS2_GUEST_BRANCH_INDIRECT_CALL &&
                  static_cast<uint32_t>(PS2Runtime::GuestBranchKind::Return) == PS2_GUEST_BRANCH_RETURN,
              "GuestBranchKind values are part of the guest ABI");

namespace
{
    PS2Runtime *rt(void *runtime)
    {
        return static_cast<PS2Runtime *>(runtime);
    }

    // Each thunk has the host's PS2Runtime* as its first argument, so the member call becomes a jump.
    bool hostDispatchGuestBranch(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc,
                                 uint32_t fallthroughPc, uint32_t kind, const char *debugName)
    {
        return rt(runtime)->dispatchGuestBranch(rdram, ctx, targetPc, sourcePc, fallthroughPc,
                                                static_cast<PS2Runtime::GuestBranchKind>(kind), debugName);
    }
    bool hostEeCheckpointDue(void *runtime, uint32_t cycles)
    {
        return rt(runtime)->eeCheckpointDue(cycles);
    }
    uint8_t hostLoad8(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
    {
        return rt(runtime)->Load8(rdram, ctx, vaddr);
    }
    uint16_t hostLoad16(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
    {
        return rt(runtime)->Load16(rdram, ctx, vaddr);
    }
    uint32_t hostLoad32(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
    {
        return rt(runtime)->Load32(rdram, ctx, vaddr);
    }
    uint64_t hostLoad64(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr)
    {
        return rt(runtime)->Load64(rdram, ctx, vaddr);
    }
    void hostLoad128(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, void *out16)
    {
        const __m128i v = rt(runtime)->Load128(rdram, ctx, vaddr);
        std::memcpy(out16, &v, sizeof(v));
    }
    void hostStore8(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint8_t value)
    {
        rt(runtime)->Store8(rdram, ctx, vaddr, value);
    }
    void hostStore16(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint16_t value)
    {
        rt(runtime)->Store16(rdram, ctx, vaddr, value);
    }
    void hostStore32(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint32_t value)
    {
        rt(runtime)->Store32(rdram, ctx, vaddr, value);
    }
    void hostStore64(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint64_t value)
    {
        rt(runtime)->Store64(rdram, ctx, vaddr, value);
    }
    void hostStore128(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, const void *value16)
    {
        __m128i v;
        std::memcpy(&v, value16, sizeof(v));
        rt(runtime)->Store128(rdram, ctx, vaddr, v);
    }
    void hostHandleSyscall(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t encodedSyscallId)
    {
        rt(runtime)->handleSyscall(rdram, ctx, encodedSyscallId);
    }
    void hostHandleBreak(void *runtime, uint8_t *rdram, R5900Context *ctx)
    {
        rt(runtime)->handleBreak(rdram, ctx);
    }
    void hostSignalException(void *runtime, R5900Context *ctx, uint32_t exception)
    {
        rt(runtime)->SignalException(ctx, static_cast<PS2Exception>(exception));
    }
    void hostExecuteVU0Microprogram(void *runtime, uint8_t *rdram, R5900Context *ctx, uint32_t address)
    {
        rt(runtime)->executeVU0Microprogram(rdram, ctx, address);
    }
    void hostTodoNamed(const char *name, uint8_t *rdram, R5900Context *ctx, void *runtime)
    {
        ps2_stubs::TODO_NAMED(name, rdram, ctx, rt(runtime));
    }

    // Syscalls and stubs by index, in ps2_call_list.h order (the guest computes the same indices from the same lists).
    template <void (*F)(uint8_t *, R5900Context *, PS2Runtime *)>
    void hostCall(uint8_t *rdram, R5900Context *ctx, void *runtime)
    {
        F(rdram, ctx, rt(runtime));
    }

    const Ps2GuestHostCall kSyscalls[] = {
#define PS2G_HOST_SYSCALL(name) &hostCall<&ps2_syscalls::name>,
        PS2_SYSCALL_LIST(PS2G_HOST_SYSCALL)
#undef PS2G_HOST_SYSCALL
    };
    const Ps2GuestHostCall kStubs[] = {
#define PS2G_HOST_STUB(name) &hostCall<&ps2_stubs::name>,
        PS2_STUB_LIST(PS2G_HOST_STUB)
#undef PS2G_HOST_STUB
    };
    static_assert(sizeof(kSyscalls) / sizeof(kSyscalls[0]) == ps2g_syscallCount(), "syscall list");
    static_assert(sizeof(kStubs) / sizeof(kStubs[0]) == ps2g_stubCount(), "stub list");

    const Ps2HostApi kHostApi = {
        sizeof(Ps2HostApi),
        PS2_GUEST_ABI_VERSION,
        sizeof(R5900Context),
        ps2g_callListHash(),
        ps2g_syscallCount(),
        ps2g_stubCount(),
        &hostDispatchGuestBranch,
        &hostEeCheckpointDue,
        &hostLoad8,
        &hostLoad16,
        &hostLoad32,
        &hostLoad64,
        &hostLoad128,
        &hostStore8,
        &hostStore16,
        &hostStore32,
        &hostStore64,
        &hostStore128,
        &hostHandleSyscall,
        &hostHandleBreak,
        &hostSignalException,
        &hostExecuteVU0Microprogram,
        &hostTodoNamed,
        kSyscalls,
        kStubs,
    };
}

const Ps2HostApi &ps2GuestHostApi()
{
    return kHostApi;
}

int32_t ps2GuestQuery(Ps2GuestRegisterFn registerFn, uint32_t &setBegin, uint32_t &setEnd)
{
    Ps2GuestTable t{};
    const int32_t r = registerFn(&kHostApi, &t);
    setBegin = t.setBegin;
    setEnd = t.setEnd;
    return r;
}

int32_t ps2GuestFill(Ps2GuestRegisterFn registerFn, uint32_t base, std::vector<PS2Runtime::RecompiledFunction> &table)
{
    std::vector<void *> raw(table.size(), nullptr);
    Ps2GuestTable t{};
    t.slots = raw.data();
    t.base = base;
    t.slotCount = static_cast<uint32_t>(raw.size());
    std::fill(table.begin(), table.end(), nullptr);
    const int32_t r = registerFn(&kHostApi, &t);
    if (r != PS2_GUEST_OK)
        return r;
    // The set stores its functions as void*; each is a function of the RecompiledFunction signature (the guest's
    // runtime pointer type is a facade with no data, passed the host's PS2Runtime*).
    for (size_t i = 0; i < raw.size(); ++i)
        table[i] = reinterpret_cast<PS2Runtime::RecompiledFunction>(raw[i]);
    return PS2_GUEST_OK;
}

int32_t ps2GuestRegisterResident(Ps2GuestRegisterFn registerFn)
{
    uint32_t begin = 0, end = 0;
    int32_t r = ps2GuestQuery(registerFn, begin, end);
    if (r != PS2_GUEST_OK)
        return r;
    // A set lives in guest RAM: aligned, non-empty, inside the 32 MB.
    if ((begin & 3u) != 0u || (end & 3u) != 0u || end <= begin || end > PS2_RAM_SIZE)
        return PS2_GUEST_ERR_RANGE;
    // Lives for the life of the process: the runtime reads it on every guest branch.
    static std::vector<PS2Runtime::RecompiledFunction> s_table;
    s_table.assign(((end - begin) >> 2) == 0u ? 1u : ((end - begin) >> 2), nullptr);
    r = ps2GuestFill(registerFn, begin, s_table);
    if (r != PS2_GUEST_OK)
        return r;
    g_ps2RecompiledFunctionTableBase = begin;
    g_ps2RecompiledFunctionTableEnd = end;
    g_ps2RecompiledFunctionTableSlotCount = (end - begin) >> 2;
    g_ps2RecompiledFunctionTable = s_table.data();
    return PS2_GUEST_OK;
}

const char *ps2GuestErrorText(int32_t error)
{
    switch (error)
    {
    case PS2_GUEST_OK:
        return "ok";
    case PS2_GUEST_ERR_ABI:
        return "built for another guest ABI (rebuild the game code)";
    case PS2_GUEST_ERR_RANGE:
        return "its addresses do not fit the table";
    default:
        return "unknown error";
    }
}
