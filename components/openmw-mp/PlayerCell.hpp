#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <algorithm>
#include <utility>
#include <tuple>

namespace mwmp
{
    enum class CellKind : std::uint8_t { Unavailable, Interior, Exterior };

    inline std::string canonicalCellId(std::string_view value)
    {
        std::string id(value);
        for (auto& ch : id)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        return id;
    }

    struct PlayerCell
    {
        CellKind kind = CellKind::Unavailable;
        std::string id; // interior record ID or exterior worldspace ID
        std::int32_t x = 0, y = 0;
        bool operator==(const PlayerCell&) const = default;
        bool operator<(const PlayerCell& other) const
        { return std::tie(kind, id, x, y) < std::tie(other.kind, other.id, other.x, other.y); }
        static PlayerCell interior(std::string_view id)
        {
            return {CellKind::Interior, canonicalCellId(id), 0, 0};
        }
        static PlayerCell exterior(std::string_view world, std::int32_t x, std::int32_t y)
        {
            return {CellKind::Exterior, canonicalCellId(world), x, y};
        }
    };

    inline bool validCell(const PlayerCell& cell)
    {
        if (cell.kind == CellKind::Unavailable)
            return cell.id.empty() && cell.x == 0 && cell.y == 0;
        if (cell.id.empty() || cell.id.size() > 256 || cell.id.find('\0') != std::string::npos
            || cell.id != canonicalCellId(cell.id)) return false;
        if (cell.kind == CellKind::Interior) return cell.x == 0 && cell.y == 0;
        return cell.kind == CellKind::Exterior && cell.x >= -1000000 && cell.x <= 1000000
            && cell.y >= -1000000 && cell.y <= 1000000;
    }

    struct CellVisibility
    {
        PlayerCell local;
        std::vector<PlayerCell> activeExteriors;
        bool visible(const PlayerCell& remote) const
        {
            if (local.kind == CellKind::Interior) return local == remote;
            if (local.kind != CellKind::Exterior || remote.kind != CellKind::Exterior || remote.id != local.id)
                return false;
            return local == remote
                || std::find(activeExteriors.begin(), activeExteriors.end(), remote) != activeExteriors.end();
        }
    };

    inline bool sameCoordinateSpace(const PlayerCell& a, const PlayerCell& b)
    {
        if (a.kind != b.kind || a.kind == CellKind::Unavailable) return false;
        return a.id == b.id;
    }
}
