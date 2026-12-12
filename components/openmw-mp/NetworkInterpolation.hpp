#pragma once
#include <components/openmw-mp/PlayerSnapshot.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>

namespace mwmp
{
    inline constexpr float interpolationTeleportDistance = 1024.f;
    inline constexpr auto npcCorrectionInterval = std::chrono::milliseconds(33);
    inline constexpr auto npcFastCorrectionInterval = std::chrono::milliseconds(16);
    inline constexpr auto npcCorrectionBudget = std::chrono::milliseconds(2);

    inline constexpr auto npcCorrectionDelay(std::chrono::steady_clock::duration work)
    {
        // Lightweight scenes can approach render-frame cadence. If native
        // binding/physics work is expensive, fall back to the previous 30Hz rate.
        return work >= npcCorrectionBudget ? npcCorrectionInterval : npcFastCorrectionInterval;
    }
    // Publication is evaluated inside the 100ms player snapshot loop.
    // A 150ms deadline actually sampled at ~200ms in the common case.
    inline constexpr auto npcPublicationInterval = std::chrono::milliseconds(100);
    inline constexpr auto npcServerMinInterval = std::chrono::milliseconds(60); // absorb arrival jitter at a nominal 100ms cadence

    inline float shortestRotationDelta(float from, float to)
    {
        return std::remainder(to - from, 6.28318530718f);
    }

    inline float interpolationFrameTime(float dt)
    {
        return std::isfinite(dt) ? std::clamp(dt, 0.f, 0.25f) : 0.f;
    }

    inline float smoothNetworkAngle(float current, float target, float alpha)
    {
        const float delta = shortestRotationDelta(current, target);
        return std::abs(delta) < 0.005f ? target
            : std::remainder(current + delta * alpha, 6.28318530718f);
    }

    struct NetworkPose
    {
        std::array<float, 3> position{}, rotation{};
        bool grounded = false;
    };

    inline float poseDistanceSquared(const NetworkPose& a, const NetworkPose& b)
    {
        float distance = 0.f;
        for (unsigned i = 0; i < 3; ++i)
        {
            const float delta = a.position[i] - b.position[i];
            distance += delta * delta;
        }
        return distance;
    }

    inline NetworkPose interpolatePose(const NetworkPose& from, const NetworkPose& to, float alpha)
    {
        if (alpha >= 1.f) return to;
        if (alpha <= 0.f) return from;
        NetworkPose result;
        result.grounded = from.grounded && to.grounded;
        for (unsigned i = 0; i < 3; ++i)
        {
            result.position[i] = std::lerp(from.position[i], to.position[i], alpha);
            result.rotation[i] = from.rotation[i] + shortestRotationDelta(from.rotation[i], to.rotation[i]) * alpha;
        }
        return result;
    }

    // Presentation-only alignment of locomotion with buffered translation.
    // Preserve the last compatible locomotion group while approaching a stop.
    inline PlayerMotion alignedPlayerMotion(const PlayerMotion& previous, const PlayerMotion& next,
        float remainingHorizontalSquared)
    {
        auto result = next;
        const auto group = previous.group;
        const bool compatible = (next.group == MotionGroup::Idle
                && group >= MotionGroup::WalkForward && group <= MotionGroup::RunRight)
            || (next.group == MotionGroup::SneakIdle
                && group >= MotionGroup::SneakForward && group <= MotionGroup::SneakRight)
            || (next.group == MotionGroup::SwimIdle
                && group >= MotionGroup::SwimWalkForward && group <= MotionGroup::SwimRunRight);
        if (compatible && remainingHorizontalSquared > 1.f)
        {
            result.group = group;
            result.speed = previous.speed;
        }
        // All head/body angles and combat state are always from the new snapshot.
        return result;
    }

    // Render-only interpolation between the current visible pose and a new authoritative
    // target. No prediction, no extrapolation, no wire timestamps or clock synchronization.
    class PlayerPoseInterpolator
    {
        NetworkPose mFrom, mTarget, mVisible;
        PlayerCell mCell;
        std::uint32_t mSequence = 0;
        float mElapsed = 0.f, mDuration = 0.1f, mSincePacket = 0.f, mArrivalInterval = 0.1f;
        bool mSnapped = false;

    public:
        bool snapped() const { return mSnapped; }
        float remainingHorizontalSquared() const
        {
            const float dx = mTarget.position[0] - mVisible.position[0];
            const float dy = mTarget.position[1] - mVisible.position[1];
            return dx * dx + dy * dy;
        }

        void reset(const PlayerSnapshot& state)
        {
            mSnapped = true;
            mFrom = mTarget = mVisible = {state.position, state.rotation, state.motion.grounded};
            mCell = state.cell;
            mSequence = state.sequence;
            mElapsed = mSincePacket = 0.f;
            mDuration = mArrivalInterval = 0.1f;
        }

        const NetworkPose& update(const PlayerSnapshot& state, float dt)
        {
            mSnapped = false;
            const float elapsed = interpolationFrameTime(dt);
            if (!mSequence) { reset(state); return mVisible; }
            // Advance the OLD target using the elapsed frame, before installing
            // any newly received target. Otherwise a packet arriving every frame
            // (e.g. at 10 FPS) can repeatedly reset the interpolation without movement.
            mElapsed = std::min(mDuration, mElapsed + elapsed);
            mVisible = interpolatePose(mFrom, mTarget, mElapsed / mDuration);
            mSincePacket = std::min(1.f, mSincePacket + elapsed);
            if (state.sequence > mSequence)
            {
                const NetworkPose next{state.position, state.rotation, state.motion.grounded};
                if (!sameCoordinateSpace(mCell, state.cell)
                    || poseDistanceSquared(mVisible, next) > interpolationTeleportDistance * interpolationTeleportDistance)
                {
                    reset(state);
                    return mVisible;
                }
                // Long gaps include idle heartbeats; do not make a resumed movement take half a second.
                if (mSincePacket >= 0.04f && mSincePacket <= 0.2f)
                    mArrivalInterval = std::lerp(mArrivalInterval, mSincePacket, 0.25f);
                else if (mSincePacket > 0.2f)
                    mArrivalInterval = 0.1f;
                mSincePacket = 0.f;
                mSequence = state.sequence;
                mCell = state.cell;
                if (next.position != mTarget.position || next.rotation != mTarget.rotation || next.grounded != mTarget.grounded)
                {
                    mFrom = mVisible;
                    mTarget = next;
                    mDuration = std::clamp(mArrivalInterval, 0.065f, 0.15f);
                    mElapsed = 0.f;
                    // Do not charge a full preceding frame to a target just received.
                    return mVisible;
                }
            }
            return mVisible;
        }
    };

    inline bool interpolationSelfTest()
    {
        if (std::abs(shortestRotationDelta(3.13f, smoothNetworkAngle(3.13f, -3.13f, 0.5f))) > 0.013f
            || smoothNetworkAngle(0.f, 0.001f, 0.5f) != 0.001f) return false;
        PlayerMotion moving, stopped;
        moving.group = MotionGroup::RunForward;
        moving.speed = 1.4f;
        stopped.headYaw = 0.5f;
        const auto buffered = alignedPlayerMotion(moving, stopped, 25.f);
        if (buffered.group != moving.group || buffered.speed != moving.speed
            || buffered.headYaw != stopped.headYaw
            || alignedPlayerMotion(moving, stopped, 0.5f).group != MotionGroup::Idle
            || alignedPlayerMotion(moving, stopped, 0.f).group != MotionGroup::Idle) return false;
        stopped.group = MotionGroup::SwimIdle;
        if (alignedPlayerMotion(moving, stopped, 25.f).group != MotionGroup::SwimIdle) return false;
        moving.group = MotionGroup::Jump;
        stopped.group = MotionGroup::Idle;
        if (alignedPlayerMotion(moving, stopped, 25.f).group != MotionGroup::Idle) return false;
        PlayerSnapshot a;
        a.sequence = 1;
        a.cell = PlayerCell::interior("mt-interpolation");
        a.rotation[2] = 3.13f;
        PlayerPoseInterpolator interpolation;
        interpolation.reset(a);
        auto b = a; b.sequence = 2; b.position[0] = 100.f; b.rotation[2] = -3.13f;
        if (interpolation.update(b, 0.1f).position[0] != 0.f) return false;
        const auto middle = interpolation.update(b, 0.05f);
        if (middle.position[0] <= 0.f || middle.position[0] >= 100.f
            || std::abs(shortestRotationDelta(a.rotation[2], middle.rotation[2])) > 0.024f) return false;
        if (interpolation.update(b, 0.2f).position != b.position) return false;
        if (interpolation.update(a, 0.1f).position != b.position) return false;
        auto heartbeat = b; ++heartbeat.sequence;
        if (interpolation.update(heartbeat, 0.25f).position != b.position) return false;
        auto c = heartbeat; ++c.sequence; c.position[0] = 200.f;
        if (interpolation.update(c, 0.25f).position != b.position
            || interpolation.update(c, 0.15f).position != c.position) return false;
        auto teleport = c; ++teleport.sequence; teleport.position[0] = 3000.f;
        if (interpolation.update(teleport, 0.01f).position != teleport.position || !interpolation.snapped()
            || interpolation.remainingHorizontalSquared() != 0.f) return false;
        auto other = teleport; ++other.sequence; other.cell = PlayerCell::interior("other");
        other.position[0] += 1.f;
        if (interpolation.update(other, 0.f).position != other.position) return false;
        auto next = other; ++next.sequence; next.position[0] += 100.f;
        interpolation.update(next, 0.1f);
        if (interpolation.update(next, -1.f).position != other.position) return false;
        if (interpolation.update(next, 0.25f).position != next.position) return false;
        // A new snapshot on every frame must not freeze the old target.
        PlayerPoseInterpolator slow;
        slow.reset(a);
        auto stream = a;
        float previous = 0.f;
        for (unsigned i = 1; i <= 12; ++i)
        {
            ++stream.sequence;
            stream.position[0] = 20.f * static_cast<float>(i);
            const float visible = slow.update(stream, 0.1f).position[0];
            if (i > 1 && (visible <= previous || visible > stream.position[0])) return false;
            previous = visible;
        }
        return slow.update(stream, 0.25f).position == stream.position;
    }
}
