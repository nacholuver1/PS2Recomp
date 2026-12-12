// Linked into every game DLL (never into the exe): the few C runtime symbols a freestanding clang build of game code
// still references. Game DLLs link with /NODEFAULTLIB /NOENTRY and must import nothing, so these are defined here:
//   - memcpy, memset, memmove: the compiler emits calls for large or variable-size copies (e.g. a struct copy);
//   - _fltused: referenced by every object that uses floating point on the MSVC target;
//   - __chkstk: the stack probe for frames of 4 KB or more (a few large game functions).
// Compiled with the same flags as the game code (-ffreestanding, so no builtin may turn these loops back into calls).
#include <stddef.h>
#include <stdint.h>

// Forward byte copy; also correct for overlap with dst below src (memmove relies on that, memcpy does not need it).
static inline void ps2gForwardCopy(void *dst, const void *src, size_t n)
{
    __asm__ volatile("rep movsb" : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
}

extern "C"
{
    int _fltused = 0;

    void *memcpy(void *dst, const void *src, size_t n)
    {
        ps2gForwardCopy(dst, src, n);
        return dst;
    }

    void *memset(void *dst, int c, size_t n)
    {
        void *d = dst;
        __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(c) : "memory");
        return dst;
    }

    void *memmove(void *dst, const void *src, size_t n)
    {
        if (n == 0 || dst == src)
            return dst;
        const uintptr_t d = reinterpret_cast<uintptr_t>(dst);
        const uintptr_t s = reinterpret_cast<uintptr_t>(src);
        if (d < s || d >= s + n)
        {
            ps2gForwardCopy(dst, src, n);
            return dst;
        }
        // Overlap with dst above src: copy backwards (direction flag set only for this instruction).
        void *dl = static_cast<char *>(dst) + n - 1;
        const void *sl = static_cast<const char *>(src) + n - 1;
        __asm__ volatile("std\n\trep movsb\n\tcld" : "+D"(dl), "+S"(sl), "+c"(n) : : "memory", "cc");
        return dst;
    }

    // Stack probe, called in the prologue of a function whose frame is 4 KB or more, with the frame size in RAX: touch
    // each 4 KB page below the caller's stack pointer in order, so Windows' guard page grows the stack one page at a
    // time. Must preserve every register except R10, R11 and the flags (the Windows x64 contract); the caller then
    // subtracts RAX from RSP itself.
    // Uses only R10 and R11 and never moves RSP, so it needs no unwind record: a stack walk inside it sees the return
    // address at [RSP], as for any leaf function.
    __attribute__((naked)) void __chkstk()
    {
        __asm__ volatile(
            "leaq 8(%rsp), %r10\n\t" // the caller's RSP (above the return address)
            "movq %rax, %r11\n\t"
            "cmpq $0x1000, %r11\n\t"
            "jb 2f\n"
            "1:\n\t"
            "subq $0x1000, %r10\n\t"
            "testq %r10, (%r10)\n\t"
            "subq $0x1000, %r11\n\t"
            "cmpq $0x1000, %r11\n\t"
            "ja 1b\n"
            "2:\n\t"
            "subq %r11, %r10\n\t"
            "testq %r10, (%r10)\n\t"
            "ret");
    }
}
