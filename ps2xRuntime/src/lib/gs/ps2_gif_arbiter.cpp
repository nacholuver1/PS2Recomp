#include <mutex>
#include "runtime/gs/ps2_gif_arbiter.h"
#include "runtime/ps2_host_gs.h"
#include <algorithm>
#include <cstring>

namespace
{
    PS2HostGs g_hostGs{};
}

void ps2SetHostGs(const PS2HostGs &hooks)
{
    g_hostGs = hooks;
}

const PS2HostGs &ps2HostGs()
{
    return g_hostGs;
}

// Walks whole GIF packets; idea from KillzoneRecomp patch 0012 (drakolordx7, MIT/GPL-3.0),
// written for this runtime.
bool ps2GifPacketWritesGsEvent(const uint8_t *data, uint32_t sizeBytes)
{
    if (!data)
        return false;
    const uint32_t qwords = sizeBytes / 16u;
    uint32_t q = 0u;
    while (q < qwords)
    {
        uint64_t lo = 0u;
        uint64_t hi = 0u;
        std::memcpy(&lo, data + q * 16u, 8u);
        std::memcpy(&hi, data + q * 16u + 8u, 8u);
        ++q;
        const uint32_t nloop = static_cast<uint32_t>(lo & 0x7FFFu);
        const uint32_t flg = static_cast<uint32_t>((lo >> 58u) & 0x3u);
        uint32_t nreg = static_cast<uint32_t>((lo >> 60u) & 0xFu);
        if (nreg == 0u)
            nreg = 16u;
        if (flg == 0u) // PACKED: only A+D (descriptor 0xE) can reach SIGNAL/FINISH/LABEL
        {
            for (uint32_t l = 0u; l < nloop; ++l)
            {
                for (uint32_t r = 0u; r < nreg; ++r, ++q)
                {
                    if (q >= qwords)
                        return false;
                    if (((hi >> (4u * r)) & 0xFu) == 0xEu)
                    {
                        const uint8_t addr = data[q * 16u + 8u];
                        if (addr >= 0x60u && addr <= 0x62u)
                            return true;
                    }
                }
            }
        }
        else if (flg == 1u) // REGLIST: two 64-bit registers per qword, addresses 0x00-0x0F only
            q += (nloop * nreg + 1u) / 2u;
        else // IMAGE (and FLG=3)
            q += nloop;
    }
    return false;
}

GifArbiter::GifArbiter(ProcessPacketFn processFn)
    : m_processFn(std::move(processFn))
{
}

bool GifArbiter::isImagePacket(const uint8_t *data, uint32_t sizeBytes)
{
    if (!data || sizeBytes < 16u)
        return false;

    uint64_t tagLo = 0;
    std::memcpy(&tagLo, data, sizeof(tagLo));
    const uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3u);
    // FLG=3 ("disabled" in the GS manual) behaves exactly like IMAGE: NLOOP qwords of image data.
    return flg == 2u || flg == 3u;
}

// Spare packet buffers, reused across drains (Kessen II 2026-11-30 battle profile: allocating, zero-filling and
// freeing one vector per packet, with large ones going back to the OS, was several percent of the game thread).
// The arbiter is used from the game thread only.
namespace
{
    std::vector<std::vector<uint8_t>> s_spareBuffers;
    // With the VU1 worker thread (PS2X_VU1_THREAD) XGKICK packets are submitted and drained from that thread too.
    // Packet order across threads is kept by the VU1 sync points; this only makes the queue itself safe.
    std::recursive_mutex s_arbiterMutex;
}

void GifArbiter::submit(GifPathId pathId, const uint8_t *data, uint32_t sizeBytes, bool path2DirectHl)
{
    if (!data || sizeBytes < 16 || !m_processFn)
        return;
    std::lock_guard<std::recursive_mutex> lock(s_arbiterMutex);

    GifArbiterPacket pkt;
    pkt.pathId = pathId;
    pkt.path2DirectHl = (pathId == GifPathId::Path2) && path2DirectHl;
    pkt.path3Image = (pathId == GifPathId::Path3) && isImagePacket(data, sizeBytes);
    if (!s_spareBuffers.empty())
    {
        pkt.data = std::move(s_spareBuffers.back());
        s_spareBuffers.pop_back();
    }
    pkt.data.assign(data, data + sizeBytes);
    m_queue.push_back(std::move(pkt));
}

void GifArbiter::drain()
{
    if (!m_processFn)
        return;
    std::lock_guard<std::recursive_mutex> lock(s_arbiterMutex);

    std::stable_sort(m_queue.begin(), m_queue.end(),
                     [](const GifArbiterPacket &a, const GifArbiterPacket &b)
                     {
                         // DIRECTHL cannot preempt PATH3 IMAGE transfers.
                         if (a.path2DirectHl != b.path2DirectHl || a.path3Image != b.path3Image)
                         {
                             if (a.path3Image && b.path2DirectHl)
                                 return true;
                             if (a.path2DirectHl && b.path3Image)
                                 return false;
                         }
                         return pathPriority(a.pathId) < pathPriority(b.pathId);
                     });

    for (size_t i = 0; i < m_queue.size(); ++i)
    {
        auto &pkt = m_queue[i];
        if (!pkt.data.empty())
        {
            const uint32_t size = static_cast<uint32_t>(pkt.data.size());
            if (g_hostGs.gifPacket)
                g_hostGs.gifPacket(g_hostGs.user, static_cast<int>(pkt.pathId), pkt.data.data(), size);
            if (!(g_hostGs.gifPacket && g_hostGs.exclusive) || ps2GifPacketWritesGsEvent(pkt.data.data(), size))
                m_processFn(pkt.data.data(), size);
        }
    }
    for (auto &pkt : m_queue)
    {
        // Keep a bounded number of buffers; very large ones (texture uploads) are not kept.
        if (s_spareBuffers.size() < 64u && pkt.data.capacity() <= (1u << 20))
        {
            pkt.data.clear();
            s_spareBuffers.push_back(std::move(pkt.data));
        }
    }
    m_queue.clear();
}

uint8_t GifArbiter::pathPriority(GifPathId id)
{
    return static_cast<uint8_t>(id);
}
