#pragma once

#include <cstddef>
#include <cstdint>

// Optional host patch of what is read from the disc image (for example another disc's voice clips).
// Nothing changes while none is installed. Install it before the game starts.
//
// Called after a successful sector read, before the data reaches guest memory: `lsn` is the first
// sector, `data` holds `bytes` bytes, `fromIop` tells an IOP module's own sceCdRead from the EE's.
// Runs on the thread that reads.
namespace ps2x::iop
{
    using HostDiscPatch = void (*)(uint32_t lsn, uint8_t *data, size_t bytes, bool fromIop);

    void setHostDiscPatch(HostDiscPatch patch);
    void applyHostDiscPatch(uint32_t lsn, uint8_t *data, size_t bytes, bool fromIop);
}
