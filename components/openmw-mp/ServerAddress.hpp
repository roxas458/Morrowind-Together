#pragma once
#include <string_view>

namespace mwmp
{
    // Canonical numeric IPv4 only. No DNS, broadcast, unspecified or multicast targets.
    inline constexpr bool validServerAddress(std::string_view address)
    {
        if (address.empty() || address.size() > 15) return false;
        for (unsigned part = 0; part < 4; ++part)
        {
            const auto dot = address.find('.');
            if ((part < 3) != (dot != std::string_view::npos)) return false;
            const auto octet = address.substr(0, dot);
            if (octet.empty() || octet.size() > 3 || (octet.size() > 1 && octet.front() == '0')) return false;
            unsigned value = 0;
            for (char c : octet)
            {
                if (c < '0' || c > '9') return false;
                value = value * 10 + static_cast<unsigned>(c - '0');
            }
            if (value > 255 || (part == 0 && (value == 0 || value >= 224))) return false;
            if (part < 3) address.remove_prefix(dot + 1);
        }
        return true;
    }

    inline constexpr bool serverAddressSelfTest()
    {
        return validServerAddress("127.0.0.1") && validServerAddress("192.168.1.10")
            && validServerAddress("26.1.2.3") && validServerAddress("10.0.0.1")
            && !validServerAddress("0.0.0.0") && !validServerAddress("224.0.0.1")
            && !validServerAddress("255.255.255.255") && !validServerAddress("127.00.0.1")
            && !validServerAddress("1.2.3.256") && !validServerAddress("1.2.3")
            && !validServerAddress("1.2.3.4.5") && !validServerAddress("localhost")
            && !validServerAddress("1.2.3.4:25565") && !validServerAddress("1.2.3.4 ");
    }
}
