#pragma once

#include <cstdint>
#include <vector>

// Optional host GS: a second renderer (for example PCSX2's hardware GS as a library) fed with the
// same GS traffic as the built-in GS frontend. Nothing changes while no hook is installed.
//
// What the host receives, in order:
// - gifPacket: every GIF packet the GIF arbiter drains, with its PATH (1..3); sizeBytes is a
//   multiple of 16 and each call starts with a GIFtag. Register writes that the HLE GS library
//   stubs (sceGsSwapDBuffDc, sceGsPutDrawEnv, ...) make straight into the built-in GS are sent as
//   small PACKED A+D packets on PATH3, so the host sees them too.
// - vsync: guest VBlankStart, after CSR.FIELD was updated; field = (tick & 1). The privileged
//   registers are in PS2Memory::gs() (GSRegisters) at that point.
// - copyFrame: called by the host window's present loop instead of the built-in GS's
//   presentation frame. Fill rgba (RGBA8, top-down) and return true; return false to show the
//   built-in GS's frame for this host frame.
// gifPacket and vsync run on the guest thread that produced them (EE game thread, VU1/XGKICK);
// copyFrame runs on the host window thread.
struct PS2HostGs
{
    void (*gifPacket)(void *user, int path, const uint8_t *data, uint32_t sizeBytes) = nullptr;
    void (*vsync)(void *user, uint64_t tick, int field) = nullptr;
    bool (*copyFrame)(void *user, std::vector<uint8_t> &rgba, uint32_t &width, uint32_t &height) = nullptr;
    void *user = nullptr;
    // true: the host GS is the only renderer. The built-in GS then sees only packets that write
    // SIGNAL / FINISH / LABEL (0x60-0x62), which set CSR bits games poll, and no longer draws
    // or uploads anything. Local-to-host (VRAM readback) transfers then return nothing.
    bool exclusive = false;
};

// Install before the game starts (before PS2Runtime::run); pass a default PS2HostGs{} to remove.
void ps2SetHostGs(const PS2HostGs &hooks);
const PS2HostGs &ps2HostGs();

// True when the packet (whole GIF packets, sizeBytes a multiple of 16) has an A+D write to
// SIGNAL, FINISH or LABEL.
bool ps2GifPacketWritesGsEvent(const uint8_t *data, uint32_t sizeBytes);
