#include <apps/openmw/mwstate/SaveFileTransaction.hpp>
#include <components/openmw-mp/ClientSaveFence.hpp>
#include <chrono>
#include <iostream>
#include <sstream>
#include <iterator>

namespace
{
    namespace fs = std::filesystem;
    void check(bool result)
    {
        if (!result) throw std::runtime_error("Save checkpoint regression failed");
    }
    std::string read(const fs::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }
    struct TestDirectory
    {
        fs::path path;
        TestDirectory()
        {
            const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
            for (unsigned i = 0; i < 100; ++i)
            {
                path = fs::temp_directory_path() / ("mt-save-test-" + std::to_string(time) + "-" + std::to_string(i));
                if (fs::create_directory(path)) return;
            }
            throw std::runtime_error("Cannot create isolated test directory");
        }
        ~TestDirectory() { std::error_code ec; fs::remove_all(path, ec); }
    };
}

int main()
{
    TestDirectory dir;
    const auto path = dir.path / "character.omwsave";
    auto verify = [](const fs::path& file) {
        if (!read(file).starts_with("VALID:")) throw std::runtime_error("Invalid fixture");
    };
    auto write = [&](const std::string& value) {
        std::istringstream in(value);
        MWState::commitSaveFile(path, in, verify);
    };
    write("VALID:first");
    write("VALID:second");
    const auto backup = MWState::saveSibling(path, ".bak");
    check(read(path) == "VALID:second" && read(backup) == "VALID:first");
    bool refused = false;
    try { write("invalid"); } catch (const std::exception&) { refused = true; }
    check(refused && read(path) == "VALID:second" && read(backup) == "VALID:first");
    check(read(MWState::saveSibling(path, ".tmp")) == "invalid");
    write("VALID:third");
    check(read(path) == "VALID:third" && read(backup) == "VALID:second");
    check(read(MWState::saveSibling(path, ".tmp")) == "invalid");
    { std::ofstream out(path); out << "corrupt"; }
    refused = false;
    try { write("VALID:fourth"); } catch (const std::exception&) { refused = true; }
    check(refused && read(path) == "corrupt" && read(backup) == "VALID:second");
    const auto journal = dir.path / "mt-uncheckpointed-transfers.log";
    mwmp::ClientSaveFence live(journal);
    check(!live.blocked() && !live.record(0, 1, 1));
    check(live.record(101, 1, 7) && live.record(101, 2, 8) && live.blocked());
    check(read(journal) == "MT1 101 1 7\nMT1 101 2 8\n");
    mwmp::ClientSaveFence restarted(journal);
    check(restarted.blocked() && !restarted.record(102, 1, 8) && !restarted.checkpointSaved());
    check(live.checkpointSaved() && !live.blocked() && !restarted.blocked());
    check(live.record(101, 3, 9) && live.checkpointSaved());
    std::cout << "MT_SAVE_CHECKPOINT_REGRESSION_OK\n";
}
