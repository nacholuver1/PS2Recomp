#include "iop_memory.h"

#include "ps2x/iop/iop_host_spu2.h"

#include <algorithm>
#include <cstring>

namespace ps2x::iop::detail
{
    namespace
    {
        constexpr uint32_t kDmaSpu0Chcr = 0x1F8010C8u;
        constexpr uint32_t kDmaSpu1Chcr = 0x1F801508u;
        constexpr uint32_t kDmaStart = 1u << 24u;
        constexpr int kDmaSpu0Irq = 0x24;
        constexpr int kDmaSpu1Irq = 0x28;
        constexpr uint32_t kDmaSio2InChcr = 0x1F801548u;
        constexpr uint32_t kDmaSio2OutChcr = 0x1F801558u;
        constexpr int kDmaSio2InIrq = 0x2C;
        constexpr int kDmaSio2OutIrq = 0x2D;
        constexpr uint64_t kSio2TransferCycles = 64u;

        uint32_t alignUp(uint32_t value, uint32_t alignment)
        {
            return (value + alignment - 1u) & ~(alignment - 1u);
        }
    }

    namespace
    {
        IopHostSpu2 g_hostSpu2{};
        bool g_hostSpu2Installed = false;
        // Raised by the host inside a hook, delivered by IopMemory::serviceHostSpu2.
        uint32_t g_hostSpu2Pending = 0u; // bit 0 IRQ, bit 1 DMA core 0 done, bit 2 DMA core 1 done
        std::vector<int16_t> g_hostSpu2Samples;
    }
}

namespace ps2x::iop
{
    void iopSetHostSpu2(const IopHostSpu2 &hooks)
    {
        detail::g_hostSpu2 = hooks;
        detail::g_hostSpu2Installed = hooks.read16 && hooks.write16 && hooks.dmaStart && hooks.advance;
    }

    const IopHostSpu2 &iopHostSpu2()
    {
        return detail::g_hostSpu2;
    }

    bool iopHasHostSpu2()
    {
        return detail::g_hostSpu2Installed;
    }

    void iopSpu2RaiseIrq()
    {
        detail::g_hostSpu2Pending |= 1u;
    }

    void iopSpu2DmaComplete(int core)
    {
        detail::g_hostSpu2Pending |= (core == 0) ? 2u : 4u;
    }

    void iopSpu2PushSamples(const int16_t *stereo, uint32_t frames)
    {
        if (stereo && frames)
            detail::g_hostSpu2Samples.insert(detail::g_hostSpu2Samples.end(), stereo, stereo + frames * 2u);
    }
}

namespace ps2x::iop::detail
{
    uint16_t IopMemory::spu2Read16(uint32_t phys) const
    {
        if (!g_hostSpu2Installed)
            return m_spu2.read16(phys);
        const uint16_t value = g_hostSpu2.read16(g_hostSpu2.user, phys, hostSpu2Cycle());
        serviceHostSpu2();
        return value;
    }

    void IopMemory::spu2Write16(uint32_t phys, uint16_t value)
    {
        if (!g_hostSpu2Installed)
        {
            m_spu2.write16(phys, value);
            return;
        }
        g_hostSpu2.write16(g_hostSpu2.user, phys, value, hostSpu2Cycle());
        serviceHostSpu2();
    }

    // Turns what the host raised into IOP interrupts (const: register reads can raise them too).
    void IopMemory::serviceHostSpu2() const
    {
        const uint32_t pending = g_hostSpu2Pending;
        if (pending == 0u)
            return;
        g_hostSpu2Pending = 0u;
        auto &self = const_cast<IopMemory &>(*this);
        if ((pending & 1u) != 0u)
            self.queueInterrupt(IopSpu2::kIrq, 0u);
        for (uint32_t core = 0; core < 2u; ++core)
        {
            if ((pending & (2u << core)) == 0u)
                continue;
            const uint32_t chcr = core == 0u ? kDmaSpu0Chcr : kDmaSpu1Chcr;
            const uint32_t madrAddress = chcr - 2u * sizeof(uint32_t);
            const uint32_t bcrAddress = chcr - sizeof(uint32_t);
            const uint32_t bcr = self.m_hardware[bcrAddress];
            const uint32_t words = std::max<uint32_t>(bcr & 0xFFFFu, 1u) * std::max<uint32_t>(bcr >> 16u, 1u);
            self.m_hardware[madrAddress] = self.m_hardware[madrAddress] + words * 4u;
            self.m_hardware[chcr] &= ~kDmaStart;
            if ((self.m_hostSpu2DmaIntoRam & (1u << core)) != 0u)
            {
                self.m_hostSpu2DmaIntoRam &= ~(1u << core);
                self.noteRamBlockWrite(0u, 0u); // the transfer's last writes
            }
            self.queueInterrupt(core == 0u ? kDmaSpu0Irq : kDmaSpu1Irq, 0u);
        }
    }

    void IopMemory::advanceHostSpu2(std::vector<int16_t> &out)
    {
        if (!g_hostSpu2Installed)
            return;
        if (m_hostSpu2DmaIntoRam != 0u)
            noteRamBlockWrite(0u, 0u); // the host may be writing IOP RAM (SPU2-to-RAM DMA in flight)
        g_hostSpu2.advance(g_hostSpu2.user, hostSpu2Cycle());
        serviceHostSpu2();
        if (!g_hostSpu2Samples.empty())
        {
            out.insert(out.end(), g_hostSpu2Samples.begin(), g_hostSpu2Samples.end());
            g_hostSpu2Samples.clear();
        }
    }

    IopMemory::IopMemory()
        : m_ram(RamSize), m_owned(RamSize), m_scratch(ScratchSize), m_spu2(m_ram)
    {
        reset();
    }

    void IopMemory::reset()
    {
        std::fill(m_ram.begin(), m_ram.end(), uint8_t{0});
        noteRamBlockWrite(0u, RamSize);
        m_hostSpu2DmaIntoRam = 0u;
        std::fill(m_owned.begin(), m_owned.end(), uint8_t{0});
        std::fill(m_scratch.begin(), m_scratch.end(), uint8_t{0});
        m_hardware.clear();
        m_allocations.clear();
        m_interruptStatus = 0;
        m_interruptMask = 0;
        m_interruptControl = 1;
        m_dmaStarts.clear();
        m_sio2.reset();
        m_spu2.reset();
    }

    uint32_t IopMemory::physicalAddress(uint32_t address) noexcept
    {
        return address & 0x1FFFFFFFu;
    }

    uint8_t IopMemory::read8Slow(uint32_t address) const
    {
        const uint32_t phys = physicalAddress(address);
        if (phys < RamSize)
            return m_ram[phys];
        ++m_nonRamAccessEpoch;
        if (phys >= ScratchBase && phys < ScratchBase + ScratchSize)
            return m_scratch[phys - ScratchBase];
        if (phys == IopSio2::kDataOut)
            return m_sio2.readData();
        if (IopSpu2::contains(phys))
            return static_cast<uint8_t>(spu2Read16(phys & ~1u) >> ((phys & 1u) * 8u));
        const uint32_t value = readHardware32(phys & ~3u);
        return static_cast<uint8_t>(value >> ((phys & 3u) * 8u));
    }

    uint16_t IopMemory::read16Slow(uint32_t address) const
    {
        const uint32_t phys = physicalAddress(address);
        if (phys + 1u < RamSize)
        {
            uint16_t value;
            std::memcpy(&value, m_ram.data() + phys, sizeof(value));
            return value;
        }
        ++m_nonRamAccessEpoch;
        if ((phys & 1u) == 0u && IopSpu2::contains(phys))
            return spu2Read16(phys);
        return static_cast<uint16_t>(read8(address) | (static_cast<uint16_t>(read8(address + 1u)) << 8u));
    }

    uint32_t IopMemory::read32Slow(uint32_t address) const
    {
        const uint32_t phys = physicalAddress(address);
        if ((phys & 3u) == 0u && phys + 3u < RamSize)
        {
            uint32_t value;
            std::memcpy(&value, m_ram.data() + phys, sizeof(value));
            return value;
        }
        ++m_nonRamAccessEpoch;
        if ((phys & 3u) == 0u && phys >= ScratchBase && phys + 3u < ScratchBase + ScratchSize)
        {
            uint32_t value;
            std::memcpy(&value, m_scratch.data() + (phys - ScratchBase), sizeof(value));
            return value;
        }
        if ((phys & 3u) == 0u && IopSpu2::contains(phys))
            return spu2Read16(phys) | (static_cast<uint32_t>(spu2Read16(phys + 2u)) << 16u);
        if (g_hostSpu2Installed && g_hostSpu2.dmaMadr && (phys == kDmaSpu0Chcr - 8u || phys == kDmaSpu1Chcr - 8u))
        {
            const uint32_t chcr = phys + 8u;
            const auto control = m_hardware.find(chcr);
            if (control != m_hardware.end() && (control->second & kDmaStart) != 0u)
                return g_hostSpu2.dmaMadr(g_hostSpu2.user, phys == kDmaSpu1Chcr - 8u ? 1 : 0);
        }
        if ((phys & 3u) == 0u && isHardwareAddress(phys))
            return readHardware32(phys);

        return static_cast<uint32_t>(read8(address)) |
               (static_cast<uint32_t>(read8(address + 1u)) << 8u) |
               (static_cast<uint32_t>(read8(address + 2u)) << 16u) |
               (static_cast<uint32_t>(read8(address + 3u)) << 24u);
    }

    void IopMemory::write8Slow(uint32_t address, uint8_t value)
    {
        const uint32_t phys = physicalAddress(address);
        if (phys < RamSize)
        {
            m_ram[phys] = value;
            markOwned(phys, sizeof(value));
            noteRamWrite(phys, value, 1u);
            return;
        }
        ++m_nonRamAccessEpoch;
        if (phys >= ScratchBase && phys < ScratchBase + ScratchSize)
        {
            m_scratch[phys - ScratchBase] = value;
            return;
        }
        if (phys == IopSio2::kDataIn)
        {
            m_sio2.writeData(value);
            return;
        }
        if (IopSpu2::contains(phys))
        {
            const uint32_t shift = (phys & 1u) * 8u;
            const uint16_t current = spu2Read16(phys & ~1u);
            spu2Write16(phys & ~1u, static_cast<uint16_t>((current & ~(0xFFu << shift)) | (static_cast<uint32_t>(value) << shift)));
            return;
        }
        const uint32_t aligned = phys & ~3u;
        uint32_t current = readHardware32(aligned);
        const uint32_t shift = (phys & 3u) * 8u;
        current = (current & ~(0xFFu << shift)) | (static_cast<uint32_t>(value) << shift);
        writeHardware32(aligned, current);
    }

    void IopMemory::write16Slow(uint32_t address, uint16_t value)
    {
        const uint32_t phys = physicalAddress(address);
        if (phys + 1u < RamSize)
        {
            std::memcpy(m_ram.data() + phys, &value, sizeof(value));
            markOwned(phys, sizeof(value));
            noteRamWrite(phys, value, 2u);
            return;
        }
        ++m_nonRamAccessEpoch;
        if ((phys & 1u) == 0u && IopSpu2::contains(phys))
        {
            spu2Write16(phys, value);
            return;
        }
        write8(address, static_cast<uint8_t>(value));
        write8(address + 1u, static_cast<uint8_t>(value >> 8u));
    }

    void IopMemory::write32Slow(uint32_t address, uint32_t value)
    {
        const uint32_t phys = physicalAddress(address);
        if ((phys & 3u) == 0u && phys + 3u < RamSize)
        {
            std::memcpy(m_ram.data() + phys, &value, sizeof(value));
            markOwned(phys, sizeof(value));
            noteRamWrite(phys, value, 4u);
            return;
        }
        ++m_nonRamAccessEpoch;
        if ((phys & 3u) == 0u && phys >= ScratchBase && phys + 3u < ScratchBase + ScratchSize)
        {
            std::memcpy(m_scratch.data() + (phys - ScratchBase), &value, sizeof(value));
            return;
        }
        if ((phys & 3u) == 0u && IopSpu2::contains(phys))
        {
            spu2Write16(phys, static_cast<uint16_t>(value));
            spu2Write16(phys + 2u, static_cast<uint16_t>(value >> 16u));
            return;
        }
        if ((phys & 3u) == 0u)
        {
            writeHardware32(phys, value);
            return;
        }
        write8(address, static_cast<uint8_t>(value));
        write8(address + 1u, static_cast<uint8_t>(value >> 8u));
        write8(address + 2u, static_cast<uint8_t>(value >> 16u));
        write8(address + 3u, static_cast<uint8_t>(value >> 24u));
    }

    bool IopMemory::readRam(uint32_t address, void *destination, size_t size) const
    {
        const uint32_t phys = physicalAddress(address);
        if ((!destination && size != 0u) || phys > RamSize || size > RamSize - phys)
            return false;
        if (size != 0u)
            std::memcpy(destination, m_ram.data() + phys, size);
        return true;
    }

    bool IopMemory::writeRam(uint32_t address, const void *source, size_t size)
    {
        const uint32_t phys = physicalAddress(address);
        if ((!source && size != 0u) || phys > RamSize || size > RamSize - phys)
            return false;
        if (size != 0u)
        {
            std::memcpy(m_ram.data() + phys, source, size);
            markOwned(phys, size);
            noteRamBlockWrite(phys, size);
        }
        return true;
    }

    void IopMemory::journalWrite(uint32_t phys, uint64_t value, uint32_t size) noexcept
    {
        if (m_writeJournal->size() >= kWriteJournalLimit)
        {
            m_writeJournalOverflowed = true;
            return;
        }
        try
        {
            m_writeJournal->push_back(WriteRecord{phys, size, value});
        }
        catch (...)
        {
            m_writeJournalOverflowed = true;
        }
    }

    void IopMemory::noteRamBlockWrite(uint32_t phys, size_t size) noexcept
    {
        (void)phys;
        (void)size;
        ++m_ramWriteEpoch;
        if (m_writeJournal != nullptr)
            m_writeJournalOverflowed = true; // not recorded value by value
    }

    bool IopMemory::zeroRam(uint32_t address, size_t size)
    {
        const uint32_t phys = physicalAddress(address);
        if (phys > RamSize || size > RamSize - phys)
            return false;
        if (size != 0u)
        {
            std::memset(m_ram.data() + phys, 0, size);
            markOwned(phys, size);
            noteRamBlockWrite(phys, size);
        }
        return true;
    }

    bool IopMemory::ownsRamRange(uint32_t address, size_t size) const
    {
        const uint32_t phys = physicalAddress(address);
        if (phys > RamSize || size > RamSize - phys)
            return false;
        return std::all_of(m_owned.begin() + phys, m_owned.begin() + phys + size,
                           [](uint8_t value)
                           { return value != 0u; });
    }

    void IopMemory::markOwned(uint32_t address, size_t size)
    {
        if (address > RamSize || size > RamSize - address)
            return;
        std::fill(m_owned.begin() + address, m_owned.begin() + address + size, uint8_t{1});
    }

    bool IopMemory::isHardwareAddress(uint32_t address) const
    {
        const uint32_t phys = physicalAddress(address);
        return (phys >= HardwareBase && phys < HardwareEnd) ||
               (phys >= Spu2Base && phys < Spu2End) ||
               (phys >= SifBase && phys < SifEnd);
    }

    uint32_t IopMemory::readHardware32(uint32_t address) const
    {
        if (IopSio2::contains(address))
            return m_sio2.read32(address);
        const auto value = m_hardware.find(address);
        if (value != m_hardware.end())
            return value->second;
        switch (address)
        {
        case 0x1F801070u:
            return m_interruptStatus;
        case 0x1F801074u:
            return m_interruptMask;
        case 0x1F801078u:
            return m_interruptControl;
        default:
            return 0u;
        }
    }

    void IopMemory::writeHardware32(uint32_t address, uint32_t value)
    {
        switch (address)
        {
        case 0x1F801070u:
            m_interruptStatus &= value;
            return;
        case 0x1F801074u:
            m_interruptMask = value;
            return;
        case 0x1F801078u:
            m_interruptControl = value & 1u;
            return;
        default:
            break;
        }

        if (IopSio2::contains(address))
        {
            writeSio2(address, value);
            return;
        }

        m_hardware[address] = value;
        if (address == kDmaSio2InChcr || address == kDmaSio2OutChcr)
        {
            runSio2Dma(address, value);
            return;
        }
        if (address != kDmaSpu0Chcr && address != kDmaSpu1Chcr)
            return;
        if (g_hostSpu2Installed)
        {
            // The host owns the transfer: CHCR.TR stays set until it reports the end.
            if ((value & kDmaStart) == 0u)
                return;
            const uint32_t chcrCore = address == kDmaSpu1Chcr ? 1u : 0u;
            const uint32_t bcr = m_hardware[address - sizeof(uint32_t)];
            const uint32_t madr = m_hardware[address - 2u * sizeof(uint32_t)] & 0x1FFFFFu;
            const uint64_t words = static_cast<uint64_t>(std::max<uint32_t>(bcr & 0xFFFFu, 1u)) * std::max<uint32_t>(bcr >> 16u, 1u);
            const uint64_t available = madr < RamSize ? (RamSize - madr) / 2u : 0u;
            const uint32_t halfwords = static_cast<uint32_t>(std::min<uint64_t>(words * 2u, available));
            // A transfer from the SPU2 writes IOP RAM through this pointer, now or as the host advances.
            if ((value & 1u) == 0u)
            {
                m_hostSpu2DmaIntoRam |= 1u << chcrCore;
                noteRamBlockWrite(madr, halfwords * 2u);
            }
            else
                m_hostSpu2DmaIntoRam &= ~(1u << chcrCore);
            g_hostSpu2.dmaStart(g_hostSpu2.user, static_cast<int>(chcrCore), reinterpret_cast<uint16_t *>(m_ram.data() + madr),
                                madr, halfwords, (value & 1u) != 0u, hostSpu2Cycle());
            serviceHostSpu2();
            return;
        }
        if ((value & kDmaStart) == 0u)
        {
            // Clearing STR aborts the channel, which is how a driver stops a looping block transfer.
            m_spu2.stopAutoDma(address == kDmaSpu1Chcr ? 1u : 0u);
            return;
        }

        const bool secondCore = address == kDmaSpu1Chcr;
        const uint32_t core = secondCore ? 1u : 0u;
        const uint32_t blockControlAddress = address - sizeof(uint32_t);
        const uint32_t madrAddress = address - 2u * sizeof(uint32_t);
        uint32_t blockControl = 0u;
        if (const auto current = m_hardware.find(blockControlAddress); current != m_hardware.end())
            blockControl = current->second;
        uint32_t madr = 0u;
        if (const auto current = m_hardware.find(madrAddress); current != m_hardware.end())
            madr = current->second;
        const uint32_t wordsPerBlock = std::max<uint32_t>(blockControl & 0xFFFFu, 1u);
        const uint32_t blockCount = std::max<uint32_t>(blockControl >> 16u, 1u);
        const uint64_t transferWords = static_cast<uint64_t>(wordsPerBlock) * blockCount;
        const bool toSpu = (value & 1u) != 0u;
        if (!toSpu)
            noteRamBlockWrite(madr & 0x1FFFFFu, 0u); // IopSpu2::startDma copies SPU2 RAM into IOP RAM
        if (!m_spu2.startDma(core, madr, static_cast<uint32_t>(transferWords * 4u), toSpu))
            return; // AutoDMA keeps CHCR busy until playback has drained it

        m_hardware[address] = value & ~kDmaStart;
        queueInterrupt(secondCore ? kDmaSpu1Irq : kDmaSpu0Irq, std::max<uint64_t>(transferWords * 2u, 64u));
    }

    void IopMemory::mixSpu2(uint32_t frames, std::vector<int16_t> &out)
    {
        m_spu2.generate(frames, out);
        for (uint32_t core = 0; core < 2u; ++core)
        {
            const uint32_t chcr = core == 0u ? kDmaSpu0Chcr : kDmaSpu1Chcr;
            const auto control = m_hardware.find(chcr);
            if (control == m_hardware.end() || (control->second & kDmaStart) == 0u)
                continue;
            // libsd reports AutoDMA progress from MADR.
            m_hardware[chcr - 2u * sizeof(uint32_t)] = m_spu2.autoDmaAddress(core);
        }
        const uint32_t events = m_spu2.takeEvents();
        if ((events & IopSpu2::EventIrq) != 0u)
            queueInterrupt(IopSpu2::kIrq, 0u);
        if ((events & IopSpu2::EventDmaDone0) != 0u)
        {
            m_hardware[kDmaSpu0Chcr] &= ~kDmaStart;
            queueInterrupt(kDmaSpu0Irq, 0u);
        }
        if ((events & IopSpu2::EventDmaDone1) != 0u)
        {
            m_hardware[kDmaSpu1Chcr] &= ~kDmaStart;
            queueInterrupt(kDmaSpu1Irq, 0u);
        }
    }

    void IopMemory::queueInterrupt(int irq, uint64_t delayCycles)
    {
        m_dmaStarts.push_back(DmaStart{irq, delayCycles});
    }

    std::optional<IopMemory::DmaStart> IopMemory::takeDmaStart() noexcept
    {
        if (m_dmaStarts.empty())
            return std::nullopt;
        const DmaStart result = m_dmaStarts.front();
        m_dmaStarts.pop_front();
        return result;
    }

    bool IopMemory::attachMemoryCard(size_t port, const std::string &path)
    {
        m_sio2.card(port).attach(path);
        return true;
    }

    void IopMemory::writeSio2(uint32_t address, uint32_t value)
    {
        m_sio2.write32(address, value);
        if (m_sio2.takeInterrupt())
            queueInterrupt(IopSio2::kIrq, kSio2TransferCycles);
    }

    void IopMemory::runSio2Dma(uint32_t chcrAddress, uint32_t chcr)
    {
        if ((chcr & kDmaStart) == 0u)
            return;
        const uint32_t madrAddress = chcrAddress - 8u;
        const uint32_t bcr = readHardware32(chcrAddress - 4u);
        uint32_t madr = readHardware32(madrAddress) & 0x1FFFFFu;
        const size_t blockSize = static_cast<size_t>(bcr & 0xFFFFu) * 4u;
        const size_t size = blockSize * std::max<uint32_t>(bcr >> 16u, 1u);
        if (madr + size <= RamSize)
        {
            if (chcrAddress == kDmaSio2InChcr)
            {
                m_sio2.dmaIn(m_ram.data() + madr, size, blockSize);
            }
            else
            {
                m_sio2.dmaOut(m_ram.data() + madr, size);
                noteRamBlockWrite(madr, size); // SIO2 wrote RAM directly
                markOwned(madr, size);
            }
            madr += static_cast<uint32_t>(size);
        }
        m_hardware[madrAddress] = madr;
        m_hardware[chcrAddress] = chcr & ~kDmaStart;
        queueInterrupt(chcrAddress == kDmaSio2InChcr ? kDmaSio2InIrq : kDmaSio2OutIrq, std::max<uint64_t>(size / 4u, 64u));
    }

    uint32_t IopMemory::allocate(uint32_t size, uint32_t alignment, std::optional<uint32_t> fixed)
    {
        size = alignUp(std::max(size, 1u), 16u);
        alignment = std::max<uint32_t>(alignment, 4u);
        uint32_t address = 0u;
        if (fixed)
        {
            address = *fixed;
            if (address < HeapBase || address > HeapLimit || size > HeapLimit - address)
                return 0u;
            for (const auto &block : m_allocations)
                if (address < block.address + block.size && block.address < address + size)
                    return 0u;
        }
        else
        {
            // First fit over address-ordered blocks, so freed IRX staging buffers are reused like sysmem does.
            address = alignUp(HeapBase, alignment);
            for (const auto &block : m_allocations)
            {
                if (address < block.address && size <= block.address - address)
                    break;
                address = std::max(address, alignUp(block.address + block.size, alignment));
            }
            if (address > HeapLimit || size > HeapLimit - address)
                return 0u;
        }
        const auto position = std::lower_bound(m_allocations.begin(), m_allocations.end(), address,
                                               [](const Allocation &block, uint32_t value)
                                               { return block.address < value; });
        m_allocations.insert(position, {address, size});
        markOwned(address, size);
        return address;
    }

    bool IopMemory::freeAllocation(uint32_t address)
    {
        const auto block = std::find_if(m_allocations.begin(), m_allocations.end(),
                                        [&](const Allocation &candidate)
                                        { return candidate.address == address; });
        if (block == m_allocations.end())
            return false;
        std::fill(m_owned.begin() + block->address,
                  m_owned.begin() + block->address + block->size,
                  uint8_t{0});
        m_allocations.erase(block);
        return true;
    }

    uint32_t IopMemory::maxFreeMemory() const
    {
        uint32_t largest = 0u;
        uint32_t cursor = HeapBase;
        for (const auto &block : m_allocations)
        {
            if (block.address > cursor)
                largest = std::max(largest, block.address - cursor);
            cursor = std::max(cursor, block.address + block.size);
        }
        return cursor < HeapLimit ? std::max(largest, HeapLimit - cursor) : largest;
    }

    std::optional<IopMemory::Allocation> IopMemory::allocationContaining(uint32_t address) const
    {
        const auto block = std::find_if(m_allocations.begin(), m_allocations.end(),
                                        [&](const Allocation &candidate)
                                        {
                                            return address >= candidate.address &&
                                                   address < candidate.address + candidate.size;
                                        });
        if (block == m_allocations.end())
            return std::nullopt;
        return *block;
    }

    std::string IopMemory::readString(uint32_t address, size_t limit) const
    {
        std::string result;
        result.reserve(std::min<size_t>(limit, 64u));
        for (size_t i = 0; i < limit; ++i)
        {
            const char ch = static_cast<char>(read8(address + static_cast<uint32_t>(i)));
            if (ch == '\0')
                break;
            result.push_back(ch);
        }
        return result;
    }
}
