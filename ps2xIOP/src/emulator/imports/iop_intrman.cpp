#include "iop_intrman.h"

#include "../core/iop_cpu.h"
#include "../core/iop_memory.h"
#include "../services/iop_rpc.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>

namespace
{
    // Diagnostics (Kessen II, 2026-11-29): interrupts handed to a guest handler, and interrupts
    // dropped because the line was disabled or had no handler when they came. Counted per line and
    // read from another host thread by ps2xIopIrqCounters(); counting never changes behaviour.
    constexpr int kCountedIrqs = 64;
    std::atomic<uint64_t> g_irqDelivered[kCountedIrqs];
    std::atomic<uint64_t> g_irqDroppedDisabled[kCountedIrqs];
    std::atomic<uint64_t> g_irqDroppedNoHandler[kCountedIrqs];

    void countIrq(std::atomic<uint64_t> *table, int irq) noexcept
    {
        if (irq >= 0 && irq < kCountedIrqs)
            table[irq].fetch_add(1, std::memory_order_relaxed);
    }
}

// "irq=delivered/disabled/nohandler" for every line that saw anything.
std::string ps2xIopIrqCounters()
{
    std::string out;
    for (int irq = 0; irq < kCountedIrqs; ++irq)
    {
        const uint64_t d = g_irqDelivered[irq].load(std::memory_order_relaxed);
        const uint64_t x = g_irqDroppedDisabled[irq].load(std::memory_order_relaxed);
        const uint64_t n = g_irqDroppedNoHandler[irq].load(std::memory_order_relaxed);
        if (d == 0 && x == 0 && n == 0)
            continue;
        char text[96];
        std::snprintf(text, sizeof(text), " %d=%llu/%llu/%llu", irq, static_cast<unsigned long long>(d),
                      static_cast<unsigned long long>(x), static_cast<unsigned long long>(n));
        out += text;
    }
    return out;
}

namespace ps2x::iop::detail
{
    IopIntrman::IopIntrman(IopMemory &memory) noexcept
        : m_memory(memory)
    {
    }

    void IopIntrman::reset()
    {
        m_handlers.clear();
        m_enabled.clear();
    }

    bool IopIntrman::dispatchImport(uint16_t ordinal, IopCpuState &cpu, IopGuestExecutor &executor)
    {
        const uint32_t a0 = cpu.gpr[4];
        const uint32_t a1 = cpu.gpr[5];
        const uint32_t a2 = cpu.gpr[6];
        const uint32_t a3 = cpu.gpr[7];
        const auto setV0 = [&](uint32_t value)
        {
            cpu.gpr[2] = value;
        };

        switch (ordinal)
        {
        case 3:
            setV0(0u);
            return true;
        case 4: // RegisterIntrHandler
            m_handlers[static_cast<int>(a0)] = {a2, a3, cpu.gpr[28]};
            setV0(0u);
            return true;
        case 5: // ReleaseIntrHandler
            m_handlers.erase(static_cast<int>(a0));
            setV0(0u);
            return true;
        case 6: // EnableIntr
            m_enabled[static_cast<int>(a0)] = true;
            if (a0 < 32u)
                m_memory.setInterruptMask(m_memory.interruptMask() | (1u << a0));
            setV0(0u);
            return true;
        case 7: // DisableIntr
            if (a1 != 0u)
                m_memory.write32(a1, a0);
            if (a0 < 32u)
                m_memory.setInterruptMask(m_memory.interruptMask() & ~(1u << a0));
            m_enabled[static_cast<int>(a0)] = false;
            setV0(0u);
            return true;
        case 8: // CpuDisableIntr
            m_memory.setInterruptControl(0u);
            setV0(0u);
            return true;
        case 9: // CpuEnableIntr
            m_memory.setInterruptControl(1u);
            setV0(0u);
            return true;
        case 14:
            setV0(a0 != 0u
                      ? executor.executeGuestFunctionWithBudget(a0, a1, a2, a3, 0u, cpu.gpr[28], 100000u)
                      : 0u);
            return true;
        case 15:
        case 16:
        case 23:
        case 24:
        case 25:
        case 28:
        case 30:
            setV0(0u);
            return true;
        case 17:
            if (a0 != 0u)
                m_memory.write32(a0, m_memory.interruptControl());
            m_memory.setInterruptControl(0u);
            setV0(0u);
            return true;
        case 18:
            m_memory.setInterruptControl(a0 != 0u ? 1u : 0u);
            setV0(0u);
            return true;
        default:
            return false;
        }
    }

    bool IopIntrman::dispatchInterrupt(int irq, IopGuestExecutor &executor) const
    {
        const auto enabled = m_enabled.find(irq);
        if (enabled == m_enabled.end() || !enabled->second)
        {
            countIrq(g_irqDroppedDisabled, irq);
            return false;
        }
        const auto handler = m_handlers.find(irq);
        if (handler == m_handlers.end() || handler->second.function == 0u)
        {
            countIrq(g_irqDroppedNoHandler, irq);
            return false;
        }
        countIrq(g_irqDelivered, irq);

        (void)executor.executeGuestFunctionWithBudget(handler->second.function,
                                                      handler->second.argument,
                                                      0u,
                                                      0u,
                                                      0u,
                                                      handler->second.gp,
                                                      100000u);
        return true;
    }
}
