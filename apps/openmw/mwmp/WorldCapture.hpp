#pragma once
#include <components/openmw-mp/WorldSync.hpp>
#include "../mwbase/world.hpp"
#include "../mwworld/timestamp.hpp"
#include "../mwworld/datetimemanager.hpp"
#include <optional>

namespace mwmp
{
    inline std::optional<WorldValues> captureWorld(MWBase::World& world)
    {
        const auto stamp = world.getTimeStamp();
        const auto* time = world.getTimeManager();
        if (!time) return std::nullopt;
        WorldValues v{stamp.getDay(), stamp.getHour(), time->getGameTimeScale(),
            world.getCurrentWeatherScriptId(), world.getNextWeatherScriptId(), world.getWeatherTransition()};
        return validWorldValues(v) ? std::optional<WorldValues>{v} : std::nullopt;
    }
}
