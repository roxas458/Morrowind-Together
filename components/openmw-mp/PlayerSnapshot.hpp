#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <components/openmw-mp/PlayerCell.hpp>
#include <components/openmw-mp/NpcCombat.hpp>

namespace mwmp
{
    // Engine-facing state must not expose CrabNet or Windows headers.
    using RemotePlayerId = std::uint64_t;
    struct PlayerAppearance
    {
        std::string race, head, hair;
        bool male = true;
        bool rightHandShown = false, leftHandShown = true;
        std::array<std::string, 19> equipment{};
        float scale = 1.f;
        bool operator==(const PlayerAppearance&) const = default;
        bool sameIdentity(const PlayerAppearance& other) const
        {
            return race == other.race && head == other.head && hair == other.hair && male == other.male && scale == other.scale;
        }
    };
    enum class MotionGroup : std::uint8_t
    {
        Idle, WalkForward, WalkBack, WalkLeft, WalkRight,
        RunForward, RunBack, RunLeft, RunRight,
        SneakIdle, SneakForward, SneakBack, SneakLeft, SneakRight,
        SwimIdle, SwimWalkForward, SwimWalkBack, SwimWalkLeft, SwimWalkRight,
        SwimRunForward, SwimRunBack, SwimRunLeft, SwimRunRight,
        TurnLeft, TurnRight, SwimTurnLeft, SwimTurnRight, Jump, Count
    };

    inline constexpr std::array<std::string_view, static_cast<unsigned>(MotionGroup::Count)> motionNames{
        "idle", "walkforward", "walkback", "walkleft", "walkright",
        "runforward", "runback", "runleft", "runright",
        "idlesneak", "sneakforward", "sneakback", "sneakleft", "sneakright",
        "idleswim", "swimwalkforward", "swimwalkback", "swimwalkleft", "swimwalkright",
        "swimrunforward", "swimrunback", "swimrunleft", "swimrunright",
        "turnleft", "turnright", "swimturnleft", "swimturnright", "jump"
    };

    inline constexpr std::uint8_t groundedMotionBit = 0x80;
    static_assert(static_cast<unsigned>(MotionGroup::Count) < groundedMotionBit);
    inline constexpr bool groundMotion(MotionGroup group)
    {
        return group < MotionGroup::SwimIdle || group == MotionGroup::TurnLeft || group == MotionGroup::TurnRight;
    }

    struct PlayerMotion
    {
        MotionGroup group = MotionGroup::Idle;
        float speed = 1.f;
        float headYaw = 0.f, headPitch = 0.f, upperBodyYaw = 0.f, legsYaw = 0.f, bodyPitch = 0.f;
        NpcCombat combat; // Visual segment only, not a gameplay event.
        bool grounded = false;
    };

    struct PlayerSnapshot
    {
        std::uint32_t sequence = 0;
        PlayerCell cell;
        std::array<float, 3> position{};
        std::array<float, 3> rotation{};
        PlayerAppearance appearance;
        PlayerMotion motion;
    };

}
