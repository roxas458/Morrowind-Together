#pragma once
#include <components/openmw-mp/JournalBinding.hpp>
#include <components/esm3/loaddial.hpp>
#include "../mwbase/environment.hpp"
#include "../mwworld/esmstore.hpp"

namespace mwmp
{
    // Resolve only exact ESM3 quest/info pairs. Never evaluate conditions or result scripts.
    inline std::optional<std::int32_t> nativeJournalIndex(std::string_view quest, std::string_view info)
    {
        if (!validJournalId(quest) || !validJournalId(info)) return std::nullopt;
        const auto* store = MWBase::Environment::get().getESMStore();
        if (!store) return std::nullopt;
        const auto* dialogue = store->get<ESM::Dialogue>().search(ESM::RefId::stringRefId(quest));
        if (!dialogue || dialogue->mType != ESM::Dialogue::Journal) return std::nullopt;
        const auto id = ESM::RefId::stringRefId(info);
        for (const auto& entry : dialogue->mInfo)
            if (entry.mId == id && entry.mData.mJournalIndex != -1 && entry.mQuestStatus != ESM::DialInfo::QS_Name)
                return entry.mData.mJournalIndex;
        return std::nullopt;
    }
}
