#include "BasePacket.hpp"
#include <components/esm/refid.hpp>
#include <limits>
#include <string>

namespace
{
    // Protocol 11: explicit tags and bounded length; independent of the C++ variant layout.
    enum : std::uint8_t { Empty = 0, String = 1, ExteriorCell = 2, Index = 3 };
    constexpr std::size_t MaxIdBytes = 1024;
}

bool mwmp::BasePacket::RW(ESM::RefId& id, bool write, bool /*compress*/)
{
    if (!packetValid || !bs)
        return packetValid = false;
    std::uint8_t tag = Empty;
    if (write)
    {
        if (id.empty()) tag = Empty;
        else if (id.is<ESM::StringRefId>()) tag = String;
        else if (id.is<ESM::ESM3ExteriorCellRefId>()) tag = ExteriorCell;
        else if (id.is<ESM::IndexRefId>()) tag = Index;
        else return packetValid = false; // Generated and ESM4 FormId need a separate authority policy.
    }
    if (!RW(tag, write))
        return false;
    switch (tag)
    {
        case Empty:
            if (!write) id = {};
            return true;
        case String:
        {
            std::string value;
            std::uint16_t size = 0;
            if (write)
            {
                value = id.getRefIdString();
                if (value.empty() || value.size() > MaxIdBytes || value.find('\0') != std::string::npos)
                    return packetValid = false;
                size = static_cast<std::uint16_t>(value.size());
            }
            if (!RW(size, write) || size == 0 || size > MaxIdBytes)
                return packetValid = false;
            if (write)
                bs->Write(static_cast<const char*>(value.data()), static_cast<unsigned int>(size));
            else
            {
                if (bs->GetNumberOfUnreadBits() < static_cast<unsigned int>(size) * 8u)
                    return packetValid = false;
                value.resize(size);
                if (!bs->Read(value.data(), static_cast<unsigned int>(size)) || value.find('\0') != std::string::npos)
                    return packetValid = false;
                id = ESM::RefId::stringRefId(value);
            }
            return true;
        }
        case ExteriorCell:
        {
            std::int32_t x = 0, y = 0;
            if (write)
            {
                const auto* cell = id.getIf<ESM::ESM3ExteriorCellRefId>();
                x = cell->getX(); y = cell->getY();
            }
            if (!RW(x, write) || !RW(y, write)) return false;
            if (!write) id = ESM::RefId::esm3ExteriorCell(x, y);
            return true;
        }
        case Index:
        {
            std::uint32_t type = 0, value = 0;
            if (write)
            {
                const auto* index = id.getIf<ESM::IndexRefId>();
                type = static_cast<std::uint32_t>(index->getRecordType());
                value = index->getValue();
            }
            if (!RW(type, write) || !RW(value, write)) return false;
            if (!write) id = ESM::RefId::index(static_cast<ESM::RecNameInts>(type), value);
            return true;
        }
        default: return packetValid = false;
    }
}
