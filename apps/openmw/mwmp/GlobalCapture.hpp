#pragma once
#include <components/openmw-mp/GlobalSync.hpp>
#include "../mwbase/world.hpp"
#include "../mwworld/globalvariablename.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<SharedGlobals> captureGlobals(const MWBase::World& world)
    {
        SharedGlobals values;
        for (const auto& [id, type] : sharedGlobalSchema)
        {
            const MWWorld::GlobalVariableName name(id);
            const char actual = world.getGlobalVariableType(name);
            if (actual == ' ') continue;
            if (actual != type) return std::nullopt;
            const SharedGlobalValue value{type, type == 'f' ? static_cast<double>(world.getGlobalFloat(name))
                : static_cast<double>(world.getGlobalInt(name))};
            if (!validSharedGlobal(id, value)) return std::nullopt;
            values.emplace(std::string(id), value);
        }
        return values;
    }
    inline bool applyGlobals(MWBase::World& world, const SharedGlobals& values)
    {
        if (!validSharedGlobals(values)) return false;
        const auto local = captureGlobals(world);
        if (!local || !sameGlobalSchema(*local, values)) return false;
        for (const auto& [id, value] : values)
        {
            if (local->at(id) == value) continue;
            const MWWorld::GlobalVariableName name(id);
            if (value.type == 'f') world.setGlobalFloat(name, static_cast<float>(value.value));
            else world.setGlobalInt(name, static_cast<int>(value.value));
        }
        return true;
    }
}
