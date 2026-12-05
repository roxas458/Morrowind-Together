#pragma once
#include <components/esm3/activespells.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm/attr.hpp>
#include <cmath>

namespace mwmp::LegacyEffect
{
    inline bool targetsAttribute(ESM::RefId id)
    {
        using M = ESM::MagicEffect;
        return id == ESM::RefId(M::DrainAttribute) || id == ESM::RefId(M::DamageAttribute)
            || id == ESM::RefId(M::RestoreAttribute) || id == ESM::RefId(M::FortifyAttribute)
            || id == ESM::RefId(M::AbsorbAttribute);
    }
    inline bool targetsSkill(ESM::RefId id)
    {
        using M = ESM::MagicEffect;
        return id == ESM::RefId(M::DrainSkill) || id == ESM::RefId(M::DamageSkill)
            || id == ESM::RefId(M::RestoreSkill) || id == ESM::RefId(M::FortifySkill)
            || id == ESM::RefId(M::AbsorbSkill);
    }
    inline bool make(ESM::ActiveEffect& effect, int id, double magnitude, double duration,
                     double timeLeft, int arg)
    {
        if (!std::isfinite(magnitude) || !std::isfinite(duration) || !std::isfinite(timeLeft))
            return false;
        effect = {};
        effect.mEffectId = ESM::MagicEffect::indexToRefId(id);
        if (effect.mEffectId.empty()) return false;
        ESM::RefId argument;
        if (targetsAttribute(effect.mEffectId))
        {
            argument = ESM::Attribute::indexToRefId(arg);
            if (argument.empty()) return false;
        }
        else if (targetsSkill(effect.mEffectId))
        {
            argument = ESM::Skill::indexToRefId(arg);
            if (argument.empty()) return false;
        }
        else if (arg != -1) return false; // no implicit conversion of local actor references
        effect.mArg = argument;
        effect.mMagnitude = effect.mMinMagnitude = effect.mMaxMagnitude = static_cast<float>(magnitude);
        effect.mDuration = static_cast<float>(duration);
        effect.mTimeLeft = static_cast<float>(timeLeft);
        return std::isfinite(effect.mMagnitude) && std::isfinite(effect.mDuration) && std::isfinite(effect.mTimeLeft);
    }
    inline unsigned int id(const ESM::ActiveEffect& effect)
    {
        const int index = ESM::MagicEffect::refIdToIndex(effect.mEffectId);
        return index < 0 ? 0u : static_cast<unsigned int>(index);
    }
    inline int arg(const ESM::ActiveEffect& effect)
    {
        const auto* value = std::get_if<ESM::RefId>(&effect.mArg);
        if (!value || value->empty()) return -1;
        if (targetsAttribute(effect.mEffectId)) return ESM::Attribute::refIdToIndex(*value);
        if (targetsSkill(effect.mEffectId)) return ESM::Skill::refIdToIndex(*value);
        return -1;
    }
}
