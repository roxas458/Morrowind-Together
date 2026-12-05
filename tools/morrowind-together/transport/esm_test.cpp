#include <components/openmw-mp/Packets/BasePacket.hpp>
#include <components/esm3/effectlist.hpp>
#include <limits>
#include <iostream>

class Probe final : public mwmp::BasePacket
{
public:
    Probe() : BasePacket(nullptr) {}
    using BasePacket::RWStat;
    using BasePacket::RWActiveEffect;
    using BasePacket::RWRecordEffect;
    void attach(RakNet::BitStream& stream) { Packet(&stream, false); }
};

// Plain fixture with the five fields of ESM::StatState<float>; actual
// ESM StatState constructor and save/load depend on the full engine library.
struct StatFixture { float mBase{}, mMod{}, mCurrent{}, mDamage{}, mProgress{}; };
// Same wire-relevant fields and types as ESM::ActiveEffect, without its
// transitive graphics dependency. The full server instantiates the same codec.
struct ActiveEffectFixture
{
    ESM::RefId mEffectId;
    float mMagnitude{}, mMinMagnitude{}, mMaxMagnitude{};
    std::variant<ESM::RefId, ESM::FormId> mArg;
    float mDuration{}, mTimeLeft{};
    std::int32_t mEffectIndex{}, mFlags{};
};

int main()
{
    Probe p;
    RakNet::BitStream stats;
    p.attach(stats);
    StatFixture original{100, 2.5f, 85.25f, 1, 0.5f}, decoded{};
    if (!p.RWStat(original, true)) return 1;
    p.attach(stats);
    if (!p.RWStat(decoded, false) || decoded.mBase != original.mBase
        || decoded.mMod != original.mMod || decoded.mCurrent != original.mCurrent
        || decoded.mDamage != original.mDamage || decoded.mProgress != original.mProgress)
        return 2;
    RakNet::BitStream shortStream;
    p.attach(shortStream);
    if (p.RWStat(decoded, false) || p.isPacketValid() || decoded.mCurrent != 85.25f) return 3;
    RakNet::BitStream nonfinite;
    p.attach(nonfinite);
    original.mCurrent = std::numeric_limits<float>::infinity();
    if (p.RWStat(original, true) || p.isPacketValid()) return 4;

    ActiveEffectFixture effect{};
    effect.mEffectId = ESM::RefId::stringRefId("fortifyattribute");
    effect.mArg = ESM::RefId::stringRefId("strength");
    effect.mMagnitude = 5; effect.mMinMagnitude = 2; effect.mMaxMagnitude = 8;
    effect.mDuration = 30; effect.mTimeLeft = 17; effect.mEffectIndex = 4;
    effect.mFlags = 1;
    RakNet::BitStream active;
    p.attach(active);
    if (!p.RWActiveEffect(effect, true)) return 5;
    p.attach(active);
    ActiveEffectFixture result{};
    if (!p.RWActiveEffect(result, false) || result.mEffectId != effect.mEffectId
        || result.mArg != effect.mArg || result.mTimeLeft != 17 || result.mEffectIndex != 4
        || result.mFlags != effect.mFlags || result.mMinMagnitude != 2 || result.mMaxMagnitude != 8)
        return 6;
    RakNet::BitStream summon;
    p.attach(summon);
    effect.mArg = ESM::FormId{4, -1};
    if (p.RWActiveEffect(effect, true) || p.isPacketValid()) return 7;
    ESM::ENAMstruct record{};
    record.mEffectID = ESM::RefId::stringRefId("fire damage");
    record.mRange = 2; record.mDuration = 4; record.mMagnMin = 5; record.mMagnMax = 9;
    RakNet::BitStream records;
    p.attach(records);
    if (!p.RWRecordEffect(record, true)) return 8;
    p.attach(records);
    ESM::ENAMstruct output{};
    if (!p.RWRecordEffect(output, false) || output.mEffectID != record.mEffectID
        || output.mRange != 2 || output.mMagnMax != 9) return 9;
    std::cout << "ESM field codecs passed\n";
    return 0;
}
