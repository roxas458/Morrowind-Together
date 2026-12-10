#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>

namespace mwmp
{
    // Cooperative packet processing: finish the current packet before yielding.
    // The time budget is soft; a single expensive handler is never interrupted.
    using RuntimeClock = std::chrono::steady_clock;
    inline constexpr unsigned serverPacketBudget = 256;
    inline constexpr auto serverPacketTimeBudget = std::chrono::milliseconds(4);
    inline constexpr auto authoritySweepInterval = std::chrono::milliseconds(50);

    class PacketDrainBudget
    {
        RuntimeClock::time_point mStart;
        unsigned mProcessed = 0;
    public:
        explicit PacketDrainBudget(RuntimeClock::time_point start) : mStart(start) {}
        bool canReceive(RuntimeClock::time_point now) const
        {
            return mProcessed < serverPacketBudget
                && (mProcessed == 0 || now - mStart < serverPacketTimeBudget);
        }
        void recordPacket() { ++mProcessed; }
        unsigned processed() const { return mProcessed; }
    };

    struct ServerRuntimeWindow
    {
        std::uint64_t ticks = 0, packets = 0, budgetStops = 0;
        std::uint64_t maxWorkUs = 0, maxSaveUs = 0;

        static std::uint64_t micros(RuntimeClock::duration elapsed)
        {
            return static_cast<std::uint64_t>(std::max<std::int64_t>(0,
                std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()));
        }
        void recordTick(unsigned count, bool stopped, RuntimeClock::duration work)
        {
            ++ticks;
            packets += count;
            if (stopped) ++budgetStops;
            maxWorkUs = std::max(maxWorkUs, micros(work));
        }
        void recordSave(RuntimeClock::duration work)
        {
            maxSaveUs = std::max(maxSaveUs, micros(work));
        }
    };

    // Client integration work only; excludes actual rendering and simulation.
    struct ClientRuntimeWindow
    {
        std::uint64_t passes = 0, totalWorkUs = 0, maxWorkUs = 0;
        std::uint64_t appearanceCaptures = 0, npcPasses = 0, objectPasses = 0;
        std::uint64_t npcFastPasses = 0, npcSlowPasses = 0, npcTotalWorkUs = 0, npcMaxWorkUs = 0;
        void recordNpcCorrection(RuntimeClock::duration work, bool fast)
        {
            const auto us = ServerRuntimeWindow::micros(work);
            ++npcPasses;
            if (fast) ++npcFastPasses; else ++npcSlowPasses;
            npcTotalWorkUs += us;
            npcMaxWorkUs = std::max(npcMaxWorkUs, us);
        }
        std::uint64_t meanNpcWorkUs() const { return npcPasses ? npcTotalWorkUs / npcPasses : 0; }
        void record(RuntimeClock::duration work)
        {
            const auto us = ServerRuntimeWindow::micros(work);
            ++passes;
            totalWorkUs += us;
            maxWorkUs = std::max(maxWorkUs, us);
        }
        std::uint64_t meanWorkUs() const { return passes ? totalWorkUs / passes : 0; }
    };

    inline bool clientRuntimeWindowSelfTest()
    {
        ClientRuntimeWindow window;
        if (window.meanWorkUs() != 0) return false;
        window.record(std::chrono::microseconds(20));
        window.record(std::chrono::microseconds(80));
        window.record(-std::chrono::microseconds(1));
        if (window.passes != 3 || window.maxWorkUs != 80 || window.meanWorkUs() != 33) return false;
        window.recordNpcCorrection(std::chrono::microseconds(500), true);
        window.recordNpcCorrection(std::chrono::microseconds(2500), false);
        if (window.npcPasses != 2 || window.npcFastPasses != 1 || window.npcSlowPasses != 1
            || window.meanNpcWorkUs() != 1500 || window.npcMaxWorkUs != 2500) return false;
        window = {};
        return !window.passes && !window.maxWorkUs && !window.meanWorkUs()
            && !window.npcPasses && !window.meanNpcWorkUs() && !window.npcMaxWorkUs;
    }

    // Deterministic regression checks, independent of OS timing and sockets.
    inline bool runtimeBudgetSelfTest()
    {
        const auto start = RuntimeClock::time_point{};
        PacketDrainBudget count(start);
        for (unsigned i = 0; i < serverPacketBudget; ++i)
        {
            if (!count.canReceive(start)) return false;
            count.recordPacket();
        }
        if (count.canReceive(start) || count.processed() != serverPacketBudget) return false;
        PacketDrainBudget timed(start);
        if (!timed.canReceive(start + serverPacketTimeBudget)) return false;
        timed.recordPacket();
        if (!timed.canReceive(start + std::chrono::milliseconds(3))
            || timed.canReceive(start + serverPacketTimeBudget)) return false;
        PacketDrainBudget next(start + serverPacketTimeBudget);
        if (!next.canReceive(start + serverPacketTimeBudget) || next.processed()) return false;
        ServerRuntimeWindow window;
        window.recordTick(2, false, std::chrono::milliseconds(1));
        window.recordTick(serverPacketBudget, true, std::chrono::milliseconds(5));
        window.recordSave(std::chrono::milliseconds(7));
        window.recordSave(std::chrono::milliseconds(2));
        return window.ticks == 2 && window.packets == serverPacketBudget + 2
            && window.budgetStops == 1 && window.maxWorkUs == 5000 && window.maxSaveUs == 7000;
    }
}
