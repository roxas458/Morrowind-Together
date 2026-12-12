#pragma once
#include <components/esm/defs.hpp>

namespace mwmp
{
    // All clients sharing this policy must use the same gameplay protocol.
    inline constexpr bool simpleContainerItemType(int type)
    {
        return type == ESM::REC_ALCH || type == ESM::REC_INGR || type == ESM::REC_MISC
            || type == ESM::REC_BOOK || type == ESM::REC_CLOT || type == ESM::REC_APPA
            || type == ESM::REC_WEAP || type == ESM::REC_ARMO || type == ESM::REC_LOCK
            || type == ESM::REC_PROB || type == ESM::REC_REPA;
    }

    // Ordinary books/notes only. Skill books and scrolls retain local gameplay.
    inline constexpr bool ordinaryBook(bool scroll, int skill)
    {
        return !scroll && skill == -1;
    }

    inline constexpr bool gameplayCompatibilitySelfTest()
    {
        return simpleContainerItemType(ESM::REC_ALCH) && simpleContainerItemType(ESM::REC_INGR)
            && simpleContainerItemType(ESM::REC_MISC) && simpleContainerItemType(ESM::REC_BOOK)
            && simpleContainerItemType(ESM::REC_CLOT) && simpleContainerItemType(ESM::REC_WEAP)
            && simpleContainerItemType(ESM::REC_ARMO) && simpleContainerItemType(ESM::REC_APPA)
            && simpleContainerItemType(ESM::REC_LOCK) && simpleContainerItemType(ESM::REC_PROB)
            && simpleContainerItemType(ESM::REC_REPA) && !simpleContainerItemType(ESM::REC_LIGH)
            && ordinaryBook(false, -1) && !ordinaryBook(true, -1)
            && !ordinaryBook(false, 0) && !ordinaryBook(false, 26);
    }
}
