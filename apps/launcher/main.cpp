#include <iostream>

#include <QDir>

#include <boost/program_options/options_description.hpp>
#include <boost/program_options/variables_map.hpp>

#include <components/debug/debugging.hpp>
#include <components/files/configurationmanager.hpp>
#include <components/files/qtconversion.hpp>
#include <components/l10n/qttranslations.hpp>
#include <components/platform/application.hpp>
#include <components/platform/platform.hpp>

#ifdef MAC_OS_X_VERSION_MIN_REQUIRED
#undef MAC_OS_X_VERSION_MIN_REQUIRED
// We need to do this because of Qt: https://bugreports.qt-project.org/browse/QTBUG-22154
#define MAC_OS_X_VERSION_MIN_REQUIRED __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__
#endif // MAC_OS_X_VERSION_MIN_REQUIRED

#include "maindialog.hpp"
#ifdef MT_LAUNCHER
#include "multiplayerdialog.hpp"
#include <QApplication>
#include <string_view>
#endif

int runLauncher(int argc, char* argv[])
{
    Platform::init();

    boost::program_options::variables_map variables;
    boost::program_options::options_description description;
    Files::ConfigurationManager configurationManager;
    configurationManager.addCommonOptions(description);
    configurationManager.readConfiguration(variables, description, true);

    Debug::setupLogging(configurationManager.getLogPath(), "Launcher");

    try
    {
        Platform::Application app(argc, argv);

        QString resourcesPath(".");
        if (!variables["resources"].empty())
        {
            resourcesPath = Files::pathToQString(variables["resources"].as<Files::MaybeQuotedPath>().u8string());
        }

        L10n::installQtTranslations(app, "launcher", resourcesPath);

        Launcher::MainDialog mainWin(configurationManager);

        Launcher::FirstRunDialogResult result = mainWin.showFirstRunDialog();
        if (result == Launcher::FirstRunDialogResultFailure)
            return 0;

        if (result == Launcher::FirstRunDialogResultContinue)
            mainWin.show();

        int exitCode = app.exec();

        return exitCode;
    }
    catch (const std::exception& e)
    {
        Log(Debug::Error) << "Unexpected exception: " << e.what();
        return 0;
    }
}

int main(int argc, char* argv[])
{
#ifdef MT_LAUNCHER
    if (argc == 6 && std::string_view(argv[1]) == "--mt-browser-test")
    {
        QApplication app(argc, argv);
        const QString ip = QString::fromLatin1(argv[2]);
        const int expectedPort = QString::fromLatin1(argv[3]).toInt();
        QLineEdit address("127.0.0.1");
        QSpinBox port;
        port.setRange(1,65535);
        port.setValue(expectedPort - 2); // registry, not the initial direct probe, must supply the actual endpoint
        const bool ok = Launcher::Multiplayer::browseServers(nullptr,address,port,ip,
            QString::fromLatin1(argv[4]).toInt(),QString::fromLatin1(argv[5]),true);
        return ok && address.text() == ip && port.value() == expectedPort ? 0 : 7;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--mt-launcher-self-test")
    {
        QApplication app(argc, argv);
        return Launcher::Multiplayer::selfTest();
    }
#endif
    return Debug::wrapApplication(runLauncher, argc, argv, "Launcher");
}
