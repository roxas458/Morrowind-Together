#pragma once
#include <components/openmw-mp/WorldStorage.hpp>
#include <components/openmw-mp/ClientSaveFence.hpp>
#include <charconv>
#include <iomanip>
#include <locale>
#include <ostream>
#include <sstream>

namespace mwmp
{
    // Match the request fields emitted by the RC4.1 client. This is diagnostic
    // only: neither an endpoint nor an origin GUID proves character ownership.
    inline std::string recoveryRequestFields(const ContainerTransfer& request)
    {
        using Fence = ClientSaveFence;
        std::ostringstream details;
        details.imbue(std::locale::classic());
        details << "cell " << static_cast<unsigned>(request.cell.kind) << ' ' << Fence::hex(request.cell.id)
            << ' ' << request.cell.x << ' ' << request.cell.y
            << "\nobject " << request.key.first << ' ' << request.key.second << ' ' << Fence::hex(request.base)
            << "\noperation " << static_cast<unsigned>(request.op) << ' ' << request.count
            << ' ' << Fence::hex(request.item) << ' ' << request.inventoryRevision
            << "\nposition " << std::setprecision(std::numeric_limits<float>::max_digits10)
            << request.dropPosition[0] << ' ' << request.dropPosition[1] << ' ' << request.dropPosition[2] << '\n';
        return details.str();
    }

    inline std::optional<std::string> decodeRecoveryHex(std::string_view input)
    {
        if (input.size() % 2 || input.size() > 1024 * 1024) return std::nullopt;
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        std::string result;
        result.reserve(input.size() / 2);
        for (std::size_t i = 0; i < input.size(); i += 2)
        {
            const int a = nibble(input[i]), b = nibble(input[i + 1]);
            if (a < 0 || b < 0) return std::nullopt;
            result += static_cast<char>(a * 16 + b);
        }
        return result;
    }

    template<class T> bool recoveryNumber(std::string_view text, T& result)
    {
        const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), result);
        return ec == std::errc{} && end == text.data() + text.size() && result != 0;
    }

    enum class RecoveryMatch { Malformed, Missing, LegacyUnverified, Mismatch, Accepted, Conflict };

    inline RecoveryMatch matchRecoveryLine(std::string_view line, const TransferReceiptHistory& history)
    {
        std::istringstream in{std::string(line)};
        in.imbue(std::locale::classic());
        std::string version, originText, sequenceText, revisionText, encoded, extra;
        TransferReceiptKey key{};
        std::uint64_t revision{};
        if (!(in >> version >> originText >> sequenceText >> revisionText)
            || !recoveryNumber(originText, key.first) || !recoveryNumber(sequenceText, key.second)
            || !recoveryNumber(revisionText, revision)) return RecoveryMatch::Malformed;
        std::optional<std::string> details;
        if (version == "MT2")
        {
            if (!(in >> encoded) || !(details = decodeRecoveryHex(encoded))) return RecoveryMatch::Malformed;
        }
        else if (version != "MT1") return RecoveryMatch::Malformed;
        if (in >> extra) return RecoveryMatch::Malformed;
        const auto receipt = history.find(key);
        if (receipt == history.end()) return RecoveryMatch::Missing;
        if (receipt->second.request.cellRevision != revision) return RecoveryMatch::Mismatch;
        if (!details) return RecoveryMatch::LegacyUnverified;
        if (!details->starts_with("server ")) return RecoveryMatch::Malformed;
        const auto first = details->find('\n');
        if (first == std::string::npos || !std::string_view(*details).substr(first + 1).starts_with("base-save "))
            return RecoveryMatch::Malformed;
        const auto second = details->find('\n', first + 1);
        if (second == std::string::npos) return RecoveryMatch::Malformed;
        if (!std::string_view(*details).substr(second + 1).starts_with(recoveryRequestFields(receipt->second.request)))
            return RecoveryMatch::Mismatch;
        if (receipt->second.status == TransferStatus::Accepted) return RecoveryMatch::Accepted;
        if (receipt->second.status == TransferStatus::Conflict) return RecoveryMatch::Conflict;
        return RecoveryMatch::Mismatch;
    }

    inline bool auditRecoveryJournal(const std::filesystem::path& path, const PersistentWorld& world, std::ostream& out)
    {
        if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > 1024 * 1024 + 128)
            throw std::runtime_error("Invalid recovery journal size");
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("Cannot open recovery journal");
        std::string line;
        std::size_t lineNo = 0, records = 0;
        bool allMatched = true;
        while (std::getline(in, line))
        {
            ++lineNo;
            if (lineNo == 1 && line.starts_with("MT-CHECKPOINT1 ")) continue;
            const auto match = matchRecoveryLine(line, world.receipts);
            const char* status = "MALFORMED";
            switch (match)
            {
                case RecoveryMatch::Missing: status = "UNKNOWN"; break;
                case RecoveryMatch::LegacyUnverified: status = "LEGACY_UNVERIFIED"; break;
                case RecoveryMatch::Mismatch: status = "MISMATCH"; break;
                case RecoveryMatch::Accepted: status = "REQUEST_MATCH_ACCEPTED"; break;
                case RecoveryMatch::Conflict: status = "REQUEST_MATCH_CONFLICT"; break;
                default: break;
            }
            allMatched &= match == RecoveryMatch::Accepted || match == RecoveryMatch::Conflict;
            ++records;
            out << "MT_RECOVERY_RECORD line=" << lineNo << " status=" << status << '\n';
        }
        if (in.bad() || !in.eof()) throw std::runtime_error("Cannot read recovery journal");
        return records != 0 && allMatched;
    }
}
