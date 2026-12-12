// Shared by the host runtime and the generated (guest) game code: the R5900 context, the guest ABI table the host
// hands to each set of game code, and a small compatibility layer.
//
// FREESTANDING. Game code is compiled on the player's PC by clang into DLLs, with clang's own resource headers only
// (no MSVC STL, no Windows SDK, no C runtime). So this header (and ps2_runtime_macros.h, ps2_guest_abi.h,
// ps2_call_list.h, runtime/ps2_memory_map.h, runtime/ps2_address.h) may include only <stdint.h>, <stddef.h> and the
// intrinsics headers. Under MSVC (the static developer build) the compat functions are the std:: ones the code used
// before, so that build computes exactly what it did.
//
// ABI (docs/first-start-build.md, steps 2 and 3). R5900Context, Ps2HostApi and Ps2GuestTable cross the boundary between
// the MSVC-built exe and clang-built DLLs: their layouts are frozen by the static_asserts below (literal numbers, so
// both compilers check the same thing), and any change bumps PS2_GUEST_ABI_VERSION. No __m128/__m128i is passed or
// returned by value across it: MSVC returns union __m128i from member functions through a hidden pointer, clang in
// xmm0, and the mismatch links silently.
#ifndef PS2_GUEST_CONTEXT_H
#define PS2_GUEST_CONTEXT_H

#include <stddef.h>
#include <stdint.h>
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#include <cmath>
#include <cstring>
#include <bit>
#elif defined(USE_SSE2NEON)
#include "sse2neon.h"
#else
#include <immintrin.h> // SSE/AVX; clang's resource header
#include <smmintrin.h> // SSE4.1
#endif

#include "ps2_call_list.h"
#include "runtime/ps2_memory_map.h"
#include "runtime/ps2_address.h"

// ---- compat layer --------------------------------------------------------------------------------------------
#if defined(_MSC_VER) && !defined(__clang__)
template <class To, class From>
static inline To ps2g_bit_cast(const From &v) { return std::bit_cast<To>(v); }
static inline void *ps2g_memcpy(void *d, const void *s, size_t n) { return std::memcpy(d, s, n); }
static inline void *ps2g_memset(void *d, int c, size_t n) { return std::memset(d, c, n); }
static inline int ps2g_countl_zero(uint32_t x) { return std::countl_zero(x); }
static inline bool ps2g_signbit(float x) { return std::signbit(x); }
static inline bool ps2g_signbit(double x) { return std::signbit(x); }
static inline double ps2g_fabs(double x) { return std::fabs(x); }
static inline double ps2g_sqrt(double x) { return std::sqrt(x); }
static inline float ps2g_sqrtf(float x) { return std::sqrt(x); }
#else
template <class To, class From>
static inline To ps2g_bit_cast(const From &v) { return __builtin_bit_cast(To, v); }
static inline void *ps2g_memcpy(void *d, const void *s, size_t n) { return __builtin_memcpy(d, s, n); }
static inline void *ps2g_memset(void *d, int c, size_t n) { return __builtin_memset(d, c, n); }
static inline int ps2g_countl_zero(uint32_t x) { return x == 0u ? 32 : __builtin_clz(x); }
static inline bool ps2g_signbit(float x) { return __builtin_signbit(x); }
static inline bool ps2g_signbit(double x) { return __builtin_signbit(x); }
static inline double ps2g_fabs(double x) { return __builtin_fabs(x); }
static inline double ps2g_sqrt(double x) { return __builtin_sqrt(x); }
static inline float ps2g_sqrtf(float x) { return __builtin_sqrtf(x); }
#endif

// The C math functions generated code and the macros call by their plain names. Under MSVC <cmath> declares them.
// A freestanding clang build has no C library: these map them to the compiler's instructions (sqrtss, andps,
// roundss; the build requires SSE4.1 and -fno-math-errno). A function not listed here fails the DLL link
// (no imports allowed), never silently.
#if !defined(_MSC_VER) || defined(__clang__)
#if !__STDC_HOSTED__
static inline float sqrtf(float x) { return __builtin_sqrtf(x); }
static inline float fabsf(float x) { return __builtin_fabsf(x); }
static inline float floorf(float x) { return __builtin_floorf(x); }
static inline float ceilf(float x) { return __builtin_ceilf(x); }
static inline float roundf(float x) { return __builtin_roundf(x); }
static inline float nearbyintf(float x) { return __builtin_nearbyintf(x); }
static inline bool isnan(float x) { return __builtin_isnan(x); }
// The generated text calls std::memcpy (about 120,000 sites) and std::signbit by those names. With no C++ library in
// a freestanding build there is no other std, so these two are provided here; the text then stays the same for the
// MSVC build, where <cstring> and <cmath> provide them.
namespace std
{
    static inline void *memcpy(void *d, const void *s, size_t n) { return __builtin_memcpy(d, s, n); }
    static inline bool signbit(float x) { return __builtin_signbit(x); }
    static inline bool signbit(double x) { return __builtin_signbit(x); }
}
#endif
#endif

enum PS2Exception
{
    EXCEPTION_TLB_REFILL = 0x02,          // TLB refill/load exception
    EXCEPTION_ADDRESS_ERROR_LOAD = 0x04,  // Address error on load
    EXCEPTION_ADDRESS_ERROR_STORE = 0x05, // Address error on store
    EXCEPTION_SYSCALL = 0x08,             // SYSCALL instruction
    EXCEPTION_BREAKPOINT = 0x09,          // BREAK instruction
    EXCEPTION_RESERVED_INSTRUCTION = 0x0A,
    EXCEPTION_INTEGER_OVERFLOW = 0x0C, // From MIPS spec
    EXCEPTION_TRAP = 0x0D,             // Trap instruction condition met
};

// PS2 CPU context (R5900)
struct alignas(16) R5900Context
{
    // General Purpose Registers (128-bit)
    __m128i r[32]; // Main registers

    // Control registers
    uint32_t pc;         // Program counter
    uint64_t insn_count; // Instruction counter
    uint64_t hi, lo;     // HI/LO registers for mult/div results
    uint64_t hi1, lo1;   // Secondary HI/LO registers for MULT1/DIV1
    uint32_t sa;         // Shift amount register

    // VU0 registers (when used in macro mode)
    __m128 vu0_vf[32];        // VU0 vector float registers
    uint16_t vi[16];          // VU0 vector integer registers
    float vu0_q;              // VU0 Q register (quotient)
    float vu0_p;              // VU0 P register (EFU result)
    float vu0_i;              // VU0 I register (integer value)
    __m128 vu0_r;             // VU0 R register
    __m128 vu0_acc;           // VU0 ACC accumulator register
    uint16_t vu0_status;      // VU0 status register
    uint32_t vu0_mac_flags;   // VU0 MAC flags
    uint32_t vu0_clip_flags;  // VU0 clipping flags
    uint32_t vu0_clip_flags2; // VU0 clipping flags
    uint32_t vu0_cmsar0;      // VU0 microprogram start address
    uint32_t vu0_cmsar1;      // VU0 microprogram start address
    uint32_t vu0_cmsar2;      // VU0 microprogram start address
    uint32_t vu0_cmsar3;      // VU0 microprogram start address
    uint32_t vu0_vpu_stat;
    uint32_t vu0_vpu_stat2; // extra VPU status (used by CR_VPU_STAT2)
    uint32_t vu0_vpu_stat3; // extra VPU status 3
    uint32_t vu0_vpu_stat4; // extra VPU status 4
    uint32_t vu0_tpc;       // TPC (VU0 PC)
    uint32_t vu0_tpc2;      // second TPC
    uint32_t vu0_fbrst;     // VIF/VU reset register
    uint32_t vu0_fbrst2;    // FBRST2
    uint32_t vu0_fbrst3;    // FBRST3
    uint32_t vu0_fbrst4;    // FBRST4
    uint32_t vu0_itop;
    uint32_t vu0_top;
    uint32_t vu0_info;
    uint32_t vu0_xitop; // VU0 XITOP - input ITOP for VIF/VU sync
    uint32_t vu0_pc;

    float vu0_cf[4]; // VU0 FMAC control floating-point registers

    // COP0 System control registers
    uint32_t cop0_index;
    uint32_t cop0_random;
    uint32_t cop0_entrylo0;
    uint32_t cop0_entrylo1;
    uint32_t cop0_context;
    uint32_t cop0_pagemask;
    uint32_t cop0_wired;
    uint32_t cop0_badvaddr;
    uint32_t cop0_count;
    uint32_t cop0_entryhi;
    uint32_t cop0_compare;
    uint32_t cop0_status;
    uint32_t cop0_cause;
    uint32_t cop0_epc;
    uint32_t cop0_prid;
    uint32_t cop0_config;
    uint32_t cop0_badpaddr;
    uint32_t cop0_debug;
    uint32_t cop0_perf;
    uint32_t cop0_taglo;
    uint32_t cop0_taghi;
    uint32_t cop0_errorepc;

    // LL/SC reservation state (not part of COP0 Status bits).
    uint32_t llbit;
    uint32_t lladdr;

    // Delay slot state tracking
    bool in_delay_slot;
    uint32_t branch_pc;

    // COP2 control registers (VU0 integer + control)
    uint32_t cop2_ccr[32];

    // FPU registers (COP1)
    float f[32];
    float f_acc;    // FPU accumulator
    uint32_t fcr31; // Control/status register

    R5900Context()
    {
        ps2g_memset(this, 0, sizeof(*this));

        // Initialize VU0 registers
        vu0_q = 1.0f; // Q register usually initialized to 1.0

        // Reset COP0 registers
        cop0_random = 47; // Start at maximum value
        // Status as the EE kernel leaves it at handoff. IE (bit 0) and EIE
        // (bit 16) are separate enables and guest code reads both; libkernel's
        // StartThread refuses to run while IE is clear.
        cop0_status = 0x00010001; // EIE | IE
        cop0_prid = 0x00002e20; // CPU ID for R5900

        in_delay_slot = false;
        branch_pc = 0;
    }


    ~R5900Context() = default;
};

static inline uint32_t getRegU32(const R5900Context *ctx, int reg)
{
    // Check if reg is valid (0-31)
    if (reg < 0 || reg > 31)
        return 0;
    if (reg == 0)
        return 0;
    return static_cast<uint32_t>(_mm_extract_epi32(ctx->r[reg], 0));
}

static inline void setReturnU32(R5900Context *ctx, uint32_t value)
{
    // R5900 sign-extends 32-bit results into 64-bit GPR, even for unsigned values.
    ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value))); // $v0
}

static inline void setReturnS32(R5900Context *ctx, int32_t value)
{
    // Signed 32-bit return should be sign-extended when observed as 64-bit.
    ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(value)); // $v0
}

static inline void setReturnU64(R5900Context *ctx, uint64_t value)
{
    // Keep both conventions: full 64-bit value in $v0 and high 32-bit in $v1.
    ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(value));
    ctx->r[3] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<uint32_t>(value >> 32)));
}

static inline void ps2TraceGuestWrite(uint8_t *rdram,
                               uint32_t guestAddr,
                               uint32_t size,
                               uint64_t valueLo,
                               uint64_t valueHi,
                               const char *op,
                               const R5900Context *ctx)
{
    (void)rdram;
    (void)guestAddr;
    (void)size;
    (void)valueLo;
    (void)valueHi;
    (void)op;
    (void)ctx;
    // TODO we dont need this anymore so on next release it will be deleted
}

static inline void ps2TraceGuestRangeWrite(uint8_t *rdram,
                                    uint32_t guestAddr,
                                    uint32_t size,
                                    const char *op,
                                    const R5900Context *ctx)
{
    (void)rdram;
    (void)guestAddr;
    (void)size;
    (void)op;
    (void)ctx;
    // TODO we dont need this anymore so on next release it will be deleted
}

// ---- guest ABI ----------------------------------------------------------------------------------------------
// Version of everything in this header that crosses the exe/DLL boundary. A game DLL built for another version
// refuses to register (its register function returns PS2_GUEST_ERR_ABI).
// 2: guest functions have the host's exact type (PS2Runtime* handle), typed slots, set identity, bind once.
#define PS2_GUEST_ABI_VERSION 2u

enum Ps2GuestError : int32_t
{
    PS2_GUEST_OK = 0,
    PS2_GUEST_ERR_ABI = 1,   // version, structure sizes or the syscall/stub lists differ between exe and set, or a
                             // second, different host table
    PS2_GUEST_ERR_RANGE = 2, // the set's addresses do not fit the table the host passed
    PS2_GUEST_ERR_SET = 3,   // the set is not the one the host asked for (a renamed or swapped set)
};

// Branch kinds as numbers; PS2Runtime::GuestBranchKind and ps2guest::GuestBranchKind are asserted equal.
enum Ps2GuestBranchKind : uint32_t
{
    PS2_GUEST_BRANCH_DIRECT_JUMP = 0,
    PS2_GUEST_BRANCH_DIRECT_CALL = 1,
    PS2_GUEST_BRANCH_INDIRECT_JUMP = 2,
    PS2_GUEST_BRANCH_INDIRECT_CALL = 3,
    PS2_GUEST_BRANCH_RETURN = 4,
};

// The host's runtime class. Host code sees its definition (ps2_runtime.h); guest code never does: to the game code a
// PS2Runtime* is an opaque handle it only passes back to the host. Every function that crosses the boundary has
// exactly this type, on both sides: the generated game functions, the host's own functions in the table (overrides,
// probes), the syscall and stub handlers (PS2Runtime::RecompiledFunction is the same type).
class PS2Runtime;
typedef void (*Ps2GuestFunction)(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

// The functions the host gives each set of game code. 128-bit values go through pointers to 16 bytes (see the ABI
// note at the top).
struct Ps2HostApi
{
    uint32_t size;         // sizeof(Ps2HostApi)
    uint32_t version;      // PS2_GUEST_ABI_VERSION
    uint32_t contextSize;  // sizeof(R5900Context)
    uint32_t callListHash; // ps2g_callListHash(): names and order of PS2_SYSCALL_LIST and PS2_STUB_LIST
    uint32_t syscallCount;
    uint32_t stubCount;
    bool (*dispatchGuestBranch)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t targetPc, uint32_t sourcePc,
                                uint32_t fallthroughPc, uint32_t kind, const char *debugName);
    bool (*eeCheckpointDue)(PS2Runtime *rt, uint32_t cycles);
    uint8_t (*load8)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr);
    uint16_t (*load16)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr);
    uint32_t (*load32)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr);
    uint64_t (*load64)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr);
    void (*load128)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, void *out16);
    void (*store8)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint8_t value);
    void (*store16)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint16_t value);
    void (*store32)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint32_t value);
    void (*store64)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, uint64_t value);
    void (*store128)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t vaddr, const void *value16);
    void (*handleSyscall)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t encodedSyscallId);
    void (*handleBreak)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx);
    void (*signalException)(PS2Runtime *rt, R5900Context *ctx, uint32_t exception);
    void (*executeVU0Microprogram)(PS2Runtime *rt, uint8_t *rdram, R5900Context *ctx, uint32_t address);
    void (*todoNamed)(const char *name, uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt);
    const Ps2GuestFunction *syscalls; // [syscallCount], PS2_SYSCALL_LIST order
    const Ps2GuestFunction *stubs;    // [stubCount], PS2_STUB_LIST order
};

// What a set's register function fills. setId names the set the host asks for ("resident", "ovl005", "audit"); a set
// with another id refuses (PS2_GUEST_ERR_SET). Query: slots == nullptr, the set writes setBegin/setEnd (its first
// function address and one past its last registered address) and returns. Fill: the host passes slotCount slots, all
// nullptr, for addresses base, base + 4, ...; the set checks that its range fits, then writes its functions.
struct Ps2GuestTable
{
    Ps2GuestFunction *slots;
    uint32_t base;
    uint32_t slotCount;
    uint32_t setBegin;
    uint32_t setEnd;
    const char *setId;
};

typedef int32_t (*Ps2GuestRegisterFn)(const Ps2HostApi *api, Ps2GuestTable *table);

// FNV-1a over "S:" + each syscall name and "T:" + each stub name, in list order: exe and set must agree on both
// lists, since guest code calls syscalls and stubs by index.
constexpr uint32_t ps2g_fnv(uint32_t h, const char *s)
{
    while (*s)
    {
        h ^= static_cast<uint8_t>(*s++);
        h *= 16777619u;
    }
    return h;
}
constexpr uint32_t ps2g_callListHash()
{
    uint32_t h = 2166136261u;
#define PS2G_HASH_SYSCALL(name) h = ps2g_fnv(ps2g_fnv(h, "S:"), #name);
#define PS2G_HASH_STUB(name) h = ps2g_fnv(ps2g_fnv(h, "T:"), #name);
    PS2_SYSCALL_LIST(PS2G_HASH_SYSCALL)
    PS2_STUB_LIST(PS2G_HASH_STUB)
#undef PS2G_HASH_SYSCALL
#undef PS2G_HASH_STUB
    return h;
}
constexpr uint32_t ps2g_syscallCount()
{
    uint32_t n = 0;
#define PS2G_COUNT(name) ++n;
    PS2_SYSCALL_LIST(PS2G_COUNT)
#undef PS2G_COUNT
    return n;
}
constexpr uint32_t ps2g_stubCount()
{
    uint32_t n = 0;
#define PS2G_COUNT(name) ++n;
    PS2_STUB_LIST(PS2G_COUNT)
#undef PS2G_COUNT
    return n;
}

// Frozen layouts (x64, both compilers). Filled in from a clang build of this header; MSVC checks the same numbers.
static_assert(sizeof(void *) == 8, "the guest ABI is x64 only");
static_assert(sizeof(__m128i) == 16 && alignof(__m128i) == 16, "__m128i layout");
static_assert(sizeof(R5900Context) == 1648, "R5900Context layout changed: bump PS2_GUEST_ABI_VERSION");
static_assert(alignof(R5900Context) == 16, "R5900Context alignment");
static_assert(offsetof(R5900Context, pc) == 512, "R5900Context layout");
static_assert(offsetof(R5900Context, hi) == 528, "R5900Context layout");
static_assert(offsetof(R5900Context, vu0_vf) == 576, "R5900Context layout");
static_assert(offsetof(R5900Context, vi) == 1088, "R5900Context layout");
static_assert(offsetof(R5900Context, vu0_acc) == 1152, "R5900Context layout");
static_assert(offsetof(R5900Context, vu0_cf) == 1260, "R5900Context layout");
static_assert(offsetof(R5900Context, llbit) == 1364, "R5900Context layout");
static_assert(offsetof(R5900Context, in_delay_slot) == 1372, "R5900Context layout");
static_assert(offsetof(R5900Context, branch_pc) == 1376, "R5900Context layout");
static_assert(offsetof(R5900Context, cop2_ccr) == 1380, "R5900Context layout");
static_assert(offsetof(R5900Context, f) == 1508, "R5900Context layout");
static_assert(offsetof(R5900Context, fcr31) == 1640, "R5900Context layout");
static_assert(sizeof(Ps2HostApi) == 24 + 19 * 8, "Ps2HostApi layout changed: bump PS2_GUEST_ABI_VERSION");
static_assert(offsetof(Ps2HostApi, dispatchGuestBranch) == 24 && offsetof(Ps2HostApi, stubs) == 24 + 18 * 8,
              "Ps2HostApi layout");
static_assert(sizeof(Ps2GuestTable) == 32 && offsetof(Ps2GuestTable, setEnd) == 20 && offsetof(Ps2GuestTable, setId) == 24,
              "Ps2GuestTable layout changed: bump PS2_GUEST_ABI_VERSION");

#endif // PS2_GUEST_CONTEXT_H
