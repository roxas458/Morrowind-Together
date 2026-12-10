#pragma once
#include <components/openmw-mp/NpcTransform.hpp>
#include <map>
#include <tuple>

namespace mwmp
{
    // A bounded presentation timeline per actor, using local packet arrival times.
    // No prediction beyond the latest authoritative pose and no native pointer caching.
    class NpcPoseTrack
    {
        NetworkPose mFrom{}, mTarget{}, mVisible{};
        std::uint32_t mSequence = 0;
        float mElapsed = 0.f, mDuration = 0.1f, mArrival = 0.1f, mSincePacket = 0.f;
    public:
        NetworkPose update(const NetworkPose& local, const NetworkPose& target, std::uint32_t sequence, float dt)
        {
            const float elapsed = interpolationFrameTime(dt);
            if (!mSequence)
            {
                mFrom = mTarget = mVisible = local;
                mElapsed = mSincePacket = 0.f;
            }
            else
            {
                mElapsed = std::min(mDuration, mElapsed + elapsed);
                mVisible = interpolatePose(mFrom, mTarget, mElapsed / mDuration);
                mSincePacket = std::min(1.f, mSincePacket + elapsed);
            }
            if (sequence <= mSequence) return mVisible;
            if (poseDistanceSquared(mVisible, target) > interpolationTeleportDistance * interpolationTeleportDistance)
            {
                mFrom = mTarget = mVisible = target;
                mElapsed = mDuration;
            }
            else if (target.position != mTarget.position || target.rotation != mTarget.rotation)
            {
                if (mSincePacket >= 0.04f && mSincePacket <= 0.30f)
                    mArrival = std::lerp(mArrival, mSincePacket, 0.25f);
                else if (mSincePacket > 0.30f)
                    mArrival = 0.1f;
                mFrom = mVisible;
                mTarget = target;
                mDuration = std::clamp(mArrival, 0.08f, 0.18f);
                mElapsed = 0.f;
            }
            mSequence = sequence;
            mSincePacket = 0.f;
            return mVisible;
        }
    };

    class NpcPoseTracks
    {
        using Key = std::tuple<RemotePlayerId, PlayerCell, std::int32_t, std::uint32_t>;
        struct Entry { std::string base; NpcPoseTrack track; bool seen = false; };
        std::map<Key, Entry> mTracks;
    public:
        void clear() { mTracks.clear(); }
        void beginPass() { for (auto& [key, entry] : mTracks) entry.seen = false; }
        void endPass() { std::erase_if(mTracks, [](const auto& entry) { return !entry.second.seen; }); }
        NetworkPose sample(RemotePlayerId owner, const NpcBatch& batch, const NpcState& actor,
            const NetworkPose& local, float elapsed)
        {
            const Key key{owner, batch.cell, actor.contentFile, actor.reference};
            auto& entry = mTracks[key];
            const auto base = canonicalCellId(actor.baseId);
            if (entry.base != base) entry = Entry{base, {}, false};
            entry.seen = true;
            return entry.track.update(local, {actor.position, actor.rotation}, batch.sequence, elapsed);
        }
    };

    inline bool npcPoseTimelineSelfTest()
    {
        NpcPoseTrack track;
        NetworkPose local{}, target{};
        target.position[0] = 100.f;
        if (track.update(local, target, 1, 0.f).position != local.position) return false;
        const auto middle = track.update(local, target, 1, 0.05f);
        if (middle.position[0] <= 0.f || middle.position[0] >= 100.f) return false;
        NetworkPose next = target; next.position[0] = 200.f;
        const auto advanced = track.update(local, next, 2, 0.05f);
        if (advanced.position != target.position) return false;
        const auto during = track.update(local, next, 2, 0.05f);
        if (during.position[0] <= 100.f || during.position[0] >= 200.f) return false;
        if (track.update(local, next, 2, 0.25f).position != next.position) return false;
        if (track.update(local, target, 1, 0.1f).position != next.position) return false;
        next.position[0] = 5000.f;
        if (track.update(local, next, 3, 0.01f).position != next.position) return false;
        // Alternating 70/130ms arrival intervals must remain monotonic and
        // bounded by the latest authoritative position.
        NpcPoseTrack jitter;
        NetworkPose goal{};
        float previous = 0.f;
        for (unsigned i = 1; i < 100; ++i)
        {
            goal.position[0] = static_cast<float>(i * 20);
            const auto at = jitter.update(local, goal, i, i % 2 ? 0.07f : 0.13f);
            if (at.position[0] < previous || at.position[0] > goal.position[0]) return false;
            previous = at.position[0];
        }
        if (jitter.update(local, goal, 99, 0.25f).position != goal.position) return false;
        if (npcCorrectionDelay(std::chrono::milliseconds(1)) != npcFastCorrectionInterval
            || npcCorrectionDelay(npcCorrectionBudget) != npcCorrectionInterval) return false;
        NpcPoseTracks tracks;
        NpcBatch batch{1, PlayerCell::interior("test"), {}, false};
        NpcState actor;
        actor.contentFile = 0;
        actor.reference = 17;
        actor.baseId = "fixture";
        actor.position[0] = 100.f;
        tracks.beginPass();
        if (tracks.sample(1, batch, actor, local, 0.f).position != local.position) return false;
        tracks.endPass();
        tracks.beginPass();
        if (tracks.sample(1, batch, actor, local, 0.1f).position != actor.position) return false;
        if (tracks.sample(2, batch, actor, local, 0.1f).position != local.position) return false;
        tracks.endPass();
        tracks.beginPass(); tracks.endPass();
        return tracks.sample(1, batch, actor, local, 0.1f).position == local.position;
    }
}
