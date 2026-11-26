#ifndef PS2_PAD_H
#define PS2_PAD_H

#include <atomic>
#include <cstddef>
#include <cstdint>

class PSPadBackend
{
public:
    PSPadBackend() = default;
    ~PSPadBackend() = default;

    bool readState(int port, int slot, uint8_t *data, size_t size);

    // Scripted input for unattended test runs: buttons in this mask (PS2 pad bit layout, 1 =
    // pressed: SELECT 0x0001, START 0x0008, UP 0x0010, RIGHT 0x0020, DOWN 0x0040, LEFT 0x0080,
    // L2 0x0100, R2 0x0200, L1 0x0400, R1 0x0800, TRIANGLE 0x1000, CIRCLE 0x2000, CROSS 0x4000,
    // SQUARE 0x8000) read as pressed in addition to the real controller or keyboard.
    void setScriptedButtons(uint16_t pressedMask) noexcept { m_scriptedButtons.store(pressedMask, std::memory_order_relaxed); }

    // Scripted sticks, packed as lx | ly << 8 | rx << 16 | ry << 24 (0x00 = left/up, 0xFF =
    // right/down). An axis byte of 0x80 (centre) leaves that axis to the real controller.
    static constexpr uint32_t kSticksCentred = 0x80808080u;
    void setScriptedSticks(uint32_t packed) noexcept { m_scriptedSticks.store(packed, std::memory_order_relaxed); }

private:
    std::atomic<uint16_t> m_scriptedButtons{0};
    std::atomic<uint32_t> m_scriptedSticks{kSticksCentred};
};

#endif
