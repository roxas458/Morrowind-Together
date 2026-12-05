#include "BasePacket.hpp"
#include <components/esm3/activespells.hpp>
#include <components/esm3/effectlist.hpp>

bool mwmp::BasePacket::RWActiveEffect(ESM::ActiveEffect& effect, bool write)
{
    if (!packetValid || !bs) return packetValid = false;
    ESM::ActiveEffect value{};
    if (write) value = effect;
    if (!RW(value.mEffectId, write) || value.mEffectId.empty())
        return packetValid = false;
    // RefNum-valued summon arguments need global reference authority first.
    // Accept only record-ID arguments, including empty.
    std::uint8_t kind = 0;
    if (write && !std::holds_alternative<ESM::RefId>(value.mArg))
        return packetValid = false;
    if (!RW(kind, write) || kind != 0) return packetValid = false;
    ESM::RefId arg;
    if (write) arg = std::get<ESM::RefId>(value.mArg);
    if (!RW(arg, write)) return false;
    value.mArg = arg;
    if (!RW(value.mMagnitude, write) || !RW(value.mMinMagnitude, write)
        || !RW(value.mMaxMagnitude, write) || !RW(value.mDuration, write)
        || !RW(value.mTimeLeft, write) || !RW(value.mEffectIndex, write)
        || !RW(value.mFlags, write))
        return false;
    if (!std::isfinite(value.mMagnitude) || !std::isfinite(value.mMinMagnitude)
        || !std::isfinite(value.mMaxMagnitude) || !std::isfinite(value.mDuration)
        || !std::isfinite(value.mTimeLeft))
        return packetValid = false;
    if (!write) effect = std::move(value);
    return true;
}

bool mwmp::BasePacket::RWRecordEffect(ESM::ENAMstruct& effect, bool write)
{
    ESM::ENAMstruct value{};
    if (write) value = effect;
    if (!RW(value.mEffectID, write) || value.mEffectID.empty()
        || !RW(value.mAttribute, write) || !RW(value.mSkill, write)
        || !RW(value.mRange, write) || !RW(value.mArea, write)
        || !RW(value.mDuration, write) || !RW(value.mMagnMax, write)
        || !RW(value.mMagnMin, write))
        return packetValid = false;
    if (value.mRange < 0 || value.mRange > 2 || value.mArea < 0 || value.mDuration < 0)
        return packetValid = false;
    if (!write) effect = std::move(value);
    return true;
}
