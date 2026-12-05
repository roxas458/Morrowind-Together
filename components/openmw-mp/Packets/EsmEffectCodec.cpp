#include "BasePacket.hpp"
#include <components/esm3/effectlist.hpp>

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
