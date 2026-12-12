#include "Discovery.hpp"
#include "ManagedServer.hpp"
#include "WorldSnapshots.hpp"
#include <memory>
#include <iostream>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <boost/program_options.hpp>
#include <components/misc/strings/algorithm.hpp>

#include <boost/filesystem/fstream.hpp>
#include <boost/iostreams/concepts.hpp>
#include <boost/iostreams/stream_buffer.hpp>

#include <components/files/configurationmanager.hpp>
#include <components/settings/parser.hpp>
#include <components/settings/settings.hpp>
#include <components/version/version.hpp>

#include <components/openmw-mp/ErrorMessages.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/NetworkMessages.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/openmw-mp/Version.hpp>

#include <BitStream.h>
#include <MessageIdentifiers.h>
#include <RakPeer.h>
#include <RakPeerInterface.h>

#include "Player.hpp"
#include "Networking.hpp"
#include "WorldStorageTest.hpp"
#include "RecoveryAudit.hpp"
#include <components/openmw-mp/RuntimeBudget.hpp>
#include "MasterClient.hpp"
#include "Utils.hpp"

#include <apps/openmw-mp/Script/Script.hpp>

#ifdef ENABLE_BREAKPAD
#include <handler/exception_handler.h>
#endif

using namespace mwmp;

#ifdef ENABLE_BREAKPAD
google_breakpad::ExceptionHandler *pHandler = 0;
#if defined(_WIN32)
bool DumpCallback(const wchar_t* _dump_dir,const wchar_t* _minidump_id,void* context,EXCEPTION_POINTERS* exinfo,MDRawAssertionInfo* assertion,bool success)
#elif defined(__linux)
bool DumpCallback(const google_breakpad::MinidumpDescriptor &md, void *context, bool success)
#endif
{
    // NO STACK USE, NO HEAP USE THERE !!!
    return success;
}

void breakpad(std::string pathToDump)
{
#ifdef _WIN32
    pHandler = new google_breakpad::ExceptionHandler(
            L"crashdumps\\",
            /*FilterCallback*/ 0,
            DumpCallback,
            0,
            google_breakpad::ExceptionHandler::HANDLER_ALL);
#else
    google_breakpad::MinidumpDescriptor md(pathToDump);
    pHandler = new google_breakpad::ExceptionHandler(
            md,
            /*FilterCallback*/ 0,
            DumpCallback,
            /*context*/ 0,
            true,
            -1
    );
#endif
}

void breakpad_close()
{
    delete pHandler;
}
#else
void breakpad(std::string pathToDump){}
void breakpad_close(){}
#endif

std::string loadSettings (const Files::ConfigurationManager& mCfgMgr, const std::string& explicitConfig)
{
    Settings::SettingsFileParser parser;
    Settings::Manager::clear();
    if (!explicitConfig.empty())
    {
        if (!std::filesystem::is_regular_file(explicitConfig))
            throw std::runtime_error("Explicit server configuration not found");
        parser.loadSettingsFile(explicitConfig, Settings::Manager::mDefaultSettings);
        return explicitConfig;
    }
    // Create the settings manager and load default settings file
    const std::string localdefault = (mCfgMgr.getLocalPath() / "tes3mp-server-default.cfg").string();
    const std::string globaldefault = (mCfgMgr.getGlobalPath() / "tes3mp-server-default.cfg").string();

    // prefer local
    if (std::filesystem::exists(localdefault))
        parser.loadSettingsFile(localdefault, Settings::Manager::mDefaultSettings);
    else if (std::filesystem::exists(globaldefault))
        parser.loadSettingsFile(globaldefault, Settings::Manager::mDefaultSettings);
    else
        throw std::runtime_error ("No default settings file found! Make sure the file \"tes3mp-server-default.cfg\" was properly installed.");

    // load user settings if they exist
    const std::string settingspath = (mCfgMgr.getUserConfigPath() / "tes3mp-server.cfg").string();
    if (std::filesystem::exists(settingspath))
        parser.loadSettingsFile(settingspath, Settings::Manager::mUserSettings);

    return settingspath;
}

class Tee : public boost::iostreams::sink
{
public:
    Tee(std::ostream &stream, std::ostream &stream2)
            : out(stream), out2(stream2)
    {
    }

    std::streamsize write(const char *str, std::streamsize size)
    {
        out.write (str, size);
        out.flush();
        out2.write (str, size);
        out2.flush();
        return size;
    }

private:
    std::ostream &out;
    std::ostream &out2;
};

boost::program_options::variables_map launchOptions(int argc, char *argv[])
{
    namespace bpo = boost::program_options;
    bpo::variables_map variables;
    bpo::options_description desc;

    desc.add_options()
            ("resources", bpo::value<std::string>()->default_value("resources"), "set resources directory")
            ("config", bpo::value<std::string>()->default_value(""), "use only the specified server configuration")
            ("headless", bpo::bool_switch()->default_value(false), "disable interactive console input")
            ("world-save", bpo::value<std::string>()->default_value(""), "opt-in persistent world file")
            ("world-save-id", bpo::value<std::string>()->default_value(""), "identity of the matching world and content profile")
            ("allow-world-rollback", bpo::bool_switch()->default_value(false), "allow explicit recovery from an older or ambiguous world generation after administrator review")
            ("mt-managed", bpo::bool_switch()->default_value(false), "launcher-owned stdin control")
            ("mt-bind-address", bpo::value<std::string>()->default_value(""), "override managed profile bind IPv4")
            ("mt-bind-port", bpo::value<int>()->default_value(0), "override managed profile port")
            ("mt-content-id", bpo::value<std::string>()->default_value(""), "separate discovery content identity")
            ("mt-hostname", bpo::value<std::string>()->default_value(""), "override server display name")
            ("mt-max-players", bpo::value<int>()->default_value(0), "override server capacity")
            ("mt-discovery", bpo::bool_switch()->default_value(false), "opt-in private discovery on game port plus one")
            ("mt-master-address", bpo::value<std::string>()->default_value(""), "private discovery registry IPv4")
            ("mt-master-port", bpo::value<unsigned>()->default_value(25561), "private discovery registry port")
            ("no-logs", bpo::value<bool>()->implicit_value(true)->default_value(false),
             "Do not write logs. Useful for daemonizing.");

    bpo::parsed_options valid_opts = bpo::command_line_parser(argc, argv).options(desc).allow_unregistered().run();

    bpo::store(valid_opts, variables);
    bpo::notify(variables);

    return variables;
}

int main(int argc, char *argv[])
{
    // Linked-executable smoke test; intentionally does not open a socket,
    // start scripts or modify the user's configuration.
    if (argc == 2 && std::string_view(argv[1]) == "--version")
    {
        std::cout << "Morrowind Together 1.0.0-rc4"
                  << " | OpenMW " << Version::getVersion()
                  << " | Protocol " << TES3MP_PROTO_VERSION << '\n';
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--runtime-budget-self-test")
    {
        if (!runtimeBudgetSelfTest())
        {
            std::cerr << "MT_RUNTIME_BUDGET_SELF_TEST_FAILED\n";
            return 1;
        }
        std::cout << "MT_RUNTIME_BUDGET_SELF_TEST_OK\n";
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--world-storage-self-test")
    {
        try
        {
            testWorldStorage(std::filesystem::path(argv[2]));
            std::cout << "MT_WORLD_STORAGE_SELF_TEST_OK\n";
            return 0;
        }
        catch (const std::exception& e)
        {
            std::cerr << "World storage self-test failed: " << e.what() << '\n';
            return 1;
        }
    }
    if ((argc == 5 && std::string_view(argv[1]) == "--mt-world-backup")
        || (argc == 6 && std::string_view(argv[1]) == "--mt-world-restore"))
    {
        try
        {
            if (argc == 5) createWorldSnapshot(std::filesystem::path(argv[2]),argv[3],argv[4]);
            else restoreWorldSnapshot(std::filesystem::path(argv[2]),argv[3],argv[4],argv[5]);
            std::cout << "MT_WORLD_SNAPSHOT_OK" << std::endl;
            return 0;
        }
        catch (const std::exception& e)
        {
            std::cerr << "World snapshot operation failed: " << e.what() << std::endl;
            return 1;
        }
    }
    if (argc == 5 && std::string_view(argv[1]) == "--mt-audit-recovery")
    {
        try
        {
            PersistentWorld state;
            if (readPersistentWorld(std::filesystem::path(argv[2]), argv[3], state) != WorldStorageStatus::Valid)
                throw std::runtime_error("Invalid or incompatible world save");
            const bool matched = auditRecoveryJournal(std::filesystem::path(argv[4]), state, std::cout);
            std::cout << "MT_RECOVERY_AUDIT " << (matched ? "REQUESTS_MATCH" : "REVIEW_REQUIRED")
                << "; diagnostic only; no character or world changes made\n";
            return matched ? 0 : 2;
        }
        catch (const std::exception& e)
        {
            std::cerr << "Recovery audit failed: " << e.what() << '\n';
            return 1;
        }
    }
    if (argc == 4 && std::string_view(argv[1]) == "--check-world-save")
    {
        try
        {
            PersistentWorld state;
            if (readPersistentWorld(std::filesystem::path(argv[2]), argv[3], state) != WorldStorageStatus::Valid)
                throw std::runtime_error("Invalid or incompatible world save");
            std::cout << "MT_WORLD_STORAGE_CHECK_OK world=" << (state.world.revision != 0)
                << " globals=" << state.globals.values.size() << " regions=" << state.weather.size()
                << " cells=" << state.cells.size() << " quests=" << state.quests.size();
            std::size_t rewards = 0;
            for (const auto& [id, values] : state.quests) rewards += values.rewards.size();
            std::cout << " rewards=" << rewards << " receipts=" << state.receipts.size() << '\n';
            return 0;
        }
        catch (const std::exception& e)
        {
            std::cerr << "World storage check failed: " << e.what() << '\n';
            return 1;
        }
    }
    if (argc == 3 && std::string_view(argv[1]) == "--check-config")
    {
        try
        {
            const std::filesystem::path path(argv[2]);
            if (!std::filesystem::is_regular_file(path))
                throw std::runtime_error("Server configuration does not exist");
            Settings::Manager::clear();
            Settings::SettingsFileParser parser;
            parser.loadSettingsFile(path, Settings::Manager::mDefaultSettings);
            const auto port = Settings::Manager::getInt("port", "General");
            const auto players = Settings::Manager::getInt("maximumPlayers", "General");
            if (port < 1 || port > 65535 || players < 1 || players > 65535)
                throw std::runtime_error("Invalid server configuration limits");
            if (Settings::Manager::getString("localAddress", "General").empty())
                throw std::runtime_error("Empty server bind address");
            std::cout << "Server configuration parsed successfully\n";
            return 0;
        }
        catch (const std::exception& e)
        {
            std::cerr << "Configuration check failed: " << e.what() << '\n';
            return 1;
        }
    }
    Settings::Manager mgr;
    Files::ConfigurationManager cfgMgr;
    auto variables = launchOptions(argc, argv);
    if (!variables["no-logs"].as<bool>())
        std::filesystem::create_directories(cfgMgr.getLogPath());
    breakpad(cfgMgr.getLogPath().string());
    loadSettings(cfgMgr, variables["config"].as<std::string>());

    std::string commitHash(Version::getCommitHash());

    int logLevel = mgr.getInt("logLevel", "General");
    if (logLevel < TimedLog::LOG_VERBOSE || logLevel > TimedLog::LOG_FATAL)
        logLevel = TimedLog::LOG_VERBOSE;

    // Some objects used to redirect cout and cerr
    // Scope must be here, so this still works inside the catch block for logging exceptions
    std::streambuf* cout_rdbuf = std::cout.rdbuf ();
    std::streambuf* cerr_rdbuf = std::cerr.rdbuf ();

    boost::iostreams::stream_buffer<Tee> coutsb;
    boost::iostreams::stream_buffer<Tee> cerrsb;

    std::ostream oldcout(cout_rdbuf);
    std::ostream oldcerr(cerr_rdbuf);

    std::ofstream logfile;

    if (!variables["no-logs"].as<bool>())
    {
        // Redirect cout and cerr to tes3mp server log

        logfile.open(cfgMgr.getLogPath() / ("tes3mp-server-" + TimedLog::getFilenameTimestamp() + ".log"));
        if (!logfile)
            throw std::runtime_error("Unable to open server log");

        coutsb.open(Tee(logfile, oldcout));
        cerrsb.open(Tee(logfile, oldcerr));

        std::cout.rdbuf(&coutsb);
        std::cerr.rdbuf(&cerrsb);
    }

    LOG_INIT(logLevel);

    int players = mgr.getInt("maximumPlayers", "General");
    const int overrideCapacity = variables["mt-max-players"].as<int>();
    if (overrideCapacity != 0) players = overrideCapacity;
    std::string hostname = variables["mt-hostname"].as<std::string>();
    if (hostname.empty()) hostname = mgr.getString("hostname", "General");
    else if (hostname.size() > 100 || std::any_of(hostname.begin(), hostname.end(), [](unsigned char c) { return c < 32 || c > 126; }))
        throw std::runtime_error("Invalid server display name");
    const bool managed = variables["mt-managed"].as<bool>();
    const std::filesystem::path worldPath(variables["world-save"].as<std::string>());
    if (managed && worldPath.empty())
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "Managed server requires persistent world storage");
        return 1;
    }
    std::unique_ptr<WorldFileLock> worldLock;
    std::unique_ptr<ManagedInput> managedInput;
    try
    {
        worldLock = std::make_unique<WorldFileLock>(worldPath);
        if (managed) managedInput = std::make_unique<ManagedInput>();
    }
    catch (const std::exception& e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "MT_MANAGED_START_REJECTED %s", e.what());
        return 1;
    }
    std::string address = mgr.getString("localAddress", "General");
    int port = mgr.getInt("port", "General");
    const auto bindAddress=variables["mt-bind-address"].as<std::string>();
    const int bindPort=variables["mt-bind-port"].as<int>();
    const auto contentId=variables["mt-content-id"].as<std::string>();
    if (!bindAddress.empty() || bindPort != 0 || !contentId.empty())
    {
        if (!managed || !validServerAddress(bindAddress) || bindPort < 1 || bindPort > 65535
            || contentId.size()!=67 || contentId.compare(0,3,"mt-")!=0
            || contentId.find_first_not_of("0123456789abcdef",3)!=std::string::npos)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR,"Invalid managed profile endpoint or content identity");
            return 1;
        }
        address=bindAddress;
        port=bindPort;
    }

    if (players < 1 || players > 65535 || port < 1 || port > 65535)
        throw std::runtime_error("Invalid server port or maximumPlayers");

    std::string password = mgr.getString("password", "General");

    std::string pluginHome = mgr.getString("home", "Plugins");
    std::string dataDirectory = Utils::convertPath(pluginHome + "/data");

    std::vector<std::string> plugins(Utils::split(mgr.getString("plugins", "Plugins"), ','));

    std::string versionInfo = Utils::getVersionInfo("TES3MP dedicated server", TES3MP_VERSION, commitHash, TES3MP_PROTO_VERSION);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "%s", versionInfo.c_str());
    
    Script::SetModDir(dataDirectory);

#ifdef ENABLE_LUA
    LangLua::AddPackagePath(Utils::convertPath(pluginHome + "/scripts/?.lua" + ";"
        + pluginHome + "/lib/lua/?.lua" + ";"));
#ifdef _WIN32
    LangLua::AddPackageCPath(Utils::convertPath(pluginHome + "/lib/?.dll"));
#else
    LangLua::AddPackageCPath(Utils::convertPath(pluginHome + "/lib/?.so"));
#endif

#endif

    int code;

    RakNet::RakPeerInterface *peer = RakNet::RakPeerInterface::GetInstance();

    std::stringstream sstr;
    sstr << TES3MP_VERSION;
    sstr << TES3MP_PROTO_VERSION;
    // Remove carriage returns added to version file on Windows
    commitHash.erase(std::remove(commitHash.begin(), commitHash.end(), '\r'), commitHash.end());
    sstr << commitHash;

    peer->SetIncomingPassword(sstr.str().c_str(), (int) sstr.str().size());

    if (RakNet::NonNumericHostString(address.c_str()))
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "You cannot use non-numeric addresses for the server.");
        return 1;
    }

    RakNet::SocketDescriptor sd((unsigned short) port, address.c_str());

    try
    {
        for (const auto& plugin : plugins)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Loading server script: %s", plugin.c_str());
            Script::LoadScript(plugin.c_str(), pluginHome.c_str());
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Loaded server script: %s", plugin.c_str());
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Starting CrabNet listener on %s:%d", address.c_str(), port);

        switch (peer->Startup((unsigned) players, &sd, 1))
        {
            case RakNet::CRABNET_STARTED:
                break;
            case RakNet::CRABNET_ALREADY_STARTED:
                throw std::runtime_error("Already started");
            case RakNet::INVALID_SOCKET_DESCRIPTORS:
                throw std::runtime_error("Incorrect port or address");
            case RakNet::INVALID_MAX_CONNECTIONS:
                throw std::runtime_error("Max players cannot be negative or 0");
            case RakNet::SOCKET_FAILED_TO_BIND:
            case RakNet::SOCKET_PORT_ALREADY_IN_USE:
            case RakNet::PORT_CANNOT_BE_ZERO:
                throw std::runtime_error("Failed to bind port. Make sure a server isn't already running on that port.");
            case RakNet::SOCKET_FAILED_TEST_SEND:
            case RakNet::SOCKET_FAMILY_NOT_SUPPORTED:
            case RakNet::FAILED_TO_CREATE_NETWORK_THREAD:
            case RakNet::COULD_NOT_GENERATE_GUID:
            case RakNet::STARTUP_OTHER_FAILURE:
                throw std::runtime_error("Cannot start server");
        }

        peer->SetMaximumIncomingConnections((unsigned short) (players));

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "CrabNet listener started; initializing server controllers");
        Networking networking(peer);
        networking.setServerPassword(password);

        if (mgr.getBool("enabled", "MasterServer"))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sharing server query info to master enabled.");
            std::string masterAddr = mgr.getString("address", "MasterServer");
            int masterPort = mgr.getInt("port", "MasterServer");
            int updateRate = mgr.getInt("rate", "MasterServer");

            // Is this an attempt to connect to the official master server at the old port? If so,
            // redirect it to the correct port for the currently used fork of RakNet
            if (Misc::StringUtils::ciEqual(masterAddr, "master.tes3mp.com") && masterPort == 25560)
            {
                masterPort = 25561;
                LOG_APPEND(TimedLog::LOG_INFO, "- switching to port %i because the correct official master server for this version is on that port",
                    masterPort);
            }

            if (updateRate < 8000)
            {
                updateRate = 8000;
                LOG_APPEND(TimedLog::LOG_INFO, "- switching to updateRate %i because the one in the server config was too low", updateRate);
            }

            networking.InitQuery(masterAddr, (unsigned short) masterPort);
            networking.getMasterClient()->SetMaxPlayers((unsigned) players);
            networking.getMasterClient()->SetUpdateRate((unsigned) updateRate);
            networking.getMasterClient()->SetHostname(hostname);
            networking.getMasterClient()->SetRuleString("CommitHash", commitHash.substr(0, 10));

            networking.getMasterClient()->Start();
        }

        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server controllers initialized; invoking post-init callbacks");
        networking.postInit();
        networking.configureWorldStorage(worldPath, variables["world-save-id"].as<std::string>(), managed,
            variables["allow-world-rollback"].as<bool>());
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Server initialization finished; entering network loop");
        std::unique_ptr<Discovery> discovery;
        if (variables["mt-discovery"].as<bool>())
        {
            try
            {
                discovery = std::make_unique<Discovery>(address, static_cast<unsigned>(port), static_cast<unsigned>(players),
                    hostname, commitHash, contentId.empty() ? variables["world-save-id"].as<std::string>() : contentId,
                    networking.isPassworded(), variables["mt-master-address"].as<std::string>(),
                    variables["mt-master-port"].as<unsigned>());
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "MT_DISCOVERY_READY port=%d", port + 1);
            }
            catch (const std::exception& e)
            {
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Discovery unavailable; direct connect remains available: %s", e.what());
            }
        }
        if (managed) std::cout << "MT_MANAGED_READY" << std::endl;
        auto nextManagedStatus = std::chrono::steady_clock::now();
        code = networking.mainLoop(managed || variables["headless"].as<bool>(), [&] {
            if (managedInput && managedInput->stopRequested())
            {
                std::cout << "MT_MANAGED_STOP_REQUESTED" << std::endl;
                networking.stopServer(0);
                return;
            }
            const auto count = static_cast<unsigned>(Players::getPlayers()->size());
            if (discovery) discovery->tick(count, networking.getSamples(), networking.getDataFileEnforcementState());
            if (managed && std::chrono::steady_clock::now() >= nextManagedStatus)
            {
                std::cout << "MT_MANAGED_PLAYERS " << count << "/" << players << std::endl;
                nextManagedStatus = std::chrono::steady_clock::now() + std::chrono::seconds(1);
            }
        });
        if (managed) std::cout << (code == 0 ? "MT_MANAGED_SAVE_OK" : "MT_MANAGED_SAVE_FAILED") << std::endl;

        if (networking.getMasterClient())
            networking.getMasterClient()->Stop();
    }
    catch (std::exception &e)
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_ERROR, "%s", e.what());
        Script::Call<Script::CallbackIdentity("OnServerScriptCrash")>(e.what());
        throw; //fall through
    }

    peer->Shutdown(300);
    RakNet::RakPeerInterface::DestroyInstance(peer);
    Script::UnloadScripts();

    if (code == 0)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Quitting peacefully.");

    LOG_QUIT();

    if (!variables["no-logs"].as<bool>())
    {
        // Restore cout and cerr
        std::cout.rdbuf(cout_rdbuf);
        std::cerr.rdbuf(cerr_rdbuf);
    }


    breakpad_close();
    return code;
}
