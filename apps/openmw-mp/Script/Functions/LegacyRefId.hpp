#pragma once
#include <components/esm/refid.hpp>
namespace mwmp::LegacyRefId
{
    // Legacy Lua expects stable NUL-terminated strings. Never return a pointer
    // into a temporary toString() value. Non-string IDs have no legacy mapping.
    inline const char* text(const ESM::RefId& id)
    {
        if (const auto* string = id.getIf<ESM::StringRefId>())
            return string->getValue().c_str();
        return "";
    }
    inline ESM::RefId from(const char* value)
    {
        return ESM::RefId::stringRefId(value ? value : "");
    }
}
