#pragma once

#include <cstdint>

// Optional host SPU2: a different SPU2 implementation (for example PCSX2's, through the kzspu2
// library) in place of the IOP emulator's own IopSpu2. Nothing changes while no hook is installed.
//
// With hooks installed (before the IOP runs), the IOP emulator routes to them:
// - every access to the SPU2 register block, IOP physical 0x1F900000-0x1F9007FF (32-bit accesses
//   become two 16-bit ones, 8-bit writes a read-modify-write of the 16-bit register);
// - IOP DMA channel 4 (core 0) and 7 (core 1): a CHCR write with TR (bit 24) set calls dmaStart.
//   CHCR.TR stays set until the host calls iopSpu2DmaComplete(core); MADR reads while it runs come
//   from dmaMadr;
// - time: advance() as IOP time passes, and nextEvent() bounds how far the IOP skips ahead while
//   every thread sleeps (in addition to maxIdleStep).
// Every call passes a monotonic IOP cycle count (36.864 MHz) that keeps counting across IOP resets.
// The host hands its mixed 48 kHz stereo to iopSpu2PushSamples, from inside advance(); the IOP
// emulator sends it on to the same audio output its own SPU2 used.
// All hooks and the iopSpu2* calls run on the thread that runs the IOP.
//
// Idea and interface after KillzoneRecomp's patch 0006 (drakolordx7), re-implemented on this base.
namespace ps2x::iop
{
    struct IopHostSpu2
    {
        void *user = nullptr;
        uint16_t (*read16)(void *user, uint32_t physAddr, uint64_t iopCycle) = nullptr;
        void (*write16)(void *user, uint32_t physAddr, uint16_t value, uint64_t iopCycle) = nullptr;
        // core 0 = DMA ch4, 1 = ch7. `ram` points at MADR inside IOP RAM and stays valid;
        // `halfwords` = BCR words * 2, clamped to the end of IOP RAM. toSpu2 = CHCR bit 0.
        void (*dmaStart)(void *user, int core, uint16_t *ram, uint32_t madr, uint32_t halfwords, bool toSpu2,
                         uint64_t iopCycle) = nullptr;
        uint32_t (*dmaMadr)(void *user, int core) = nullptr; // optional: MADR while the transfer runs
        void (*advance)(void *user, uint64_t iopCycle) = nullptr;
        uint64_t (*nextEvent)(void *user) = nullptr; // optional: next SPU2 event cycle; UINT64_MAX = none
        void (*reset)(void *user, uint64_t iopCycle) = nullptr; // optional: IOP reset
        uint64_t maxIdleStep = 768u * 32u; // longest idle skip while installed (32 output samples)
    };

    void iopSetHostSpu2(const IopHostSpu2 &hooks);
    const IopHostSpu2 &iopHostSpu2();
    [[nodiscard]] bool iopHasHostSpu2();

    // For the host, from inside a hook: queued, then delivered by the emulator as IOP interrupts.
    // SPU2 IRQ -> interrupt 9; DMA end -> CHCR.TR cleared, MADR = end, interrupt 0x24 / 0x28.
    void iopSpu2RaiseIrq();
    void iopSpu2DmaComplete(int core);
    // Mixed output, interleaved L/R.
    void iopSpu2PushSamples(const int16_t *stereo, uint32_t frames);
}
