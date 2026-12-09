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
#include <QEventLoop>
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
    if (argc == 5 && std::string_view(argv[1]) == "--mt-mod-manager-test")
    {
        QApplication app(argc, argv);
        try
        {
            QFile file(QString::fromLocal8Bit(argv[4]));
            if (!file.open(QIODevice::ReadOnly) || file.size()>512*1024) return 14;
            const auto local=Launcher::Multiplayer::parseManifest(file.read(512*1024+1));
            const auto remote=Launcher::Multiplayer::fetchServerMods(nullptr,QString::fromLatin1(argv[2]),
                QString::fromLatin1(argv[3]).toInt());
            if (!remote.complete || !remote.buildMatches || !remote.enforced) return 14;
            return Launcher::Multiplayer::modsMatch(local,remote.entries)?0:13;
        }
        catch (const std::exception&) { return 14; }
    }
    if (argc == 5 && std::string_view(argv[1]) == "--mt-managed-test")
    {
        QApplication app(argc, argv);
        const QDir root(QCoreApplication::applicationDirPath());
        auto& controller = Launcher::Multiplayer::managedServer();
        const QString profile = QString::fromLocal8Bit(argv[2]);
        const QString identity = QString::fromLatin1(argv[3]);
        const int port = QString::fromLatin1(argv[4]).toInt();
        QEventLoop loop;
        QTimer poll;
        int phase = 0, result = 8;
        QElapsedTimer clock;
        clock.start();
        const QStringList args{"--config", profile+"/server.cfg", "--world-save",profile+"/world.mtw",
            "--world-save-id",identity,"--mt-managed","--headless","--no-logs",
            "--mt-hostname","Managed CI server","--mt-max-players","6"};
        QObject::connect(&poll,&QTimer::timeout,&loop,[&] {
            if (clock.elapsed() > 35000)
            {
                controller.stop(); result = 9;
                if (!controller.active()) loop.quit();
                return;
            }
            if (phase == 0 && controller.isReady() && controller.players() == "0/6")
            { phase = 1; controller.stop(true); }
            else if (phase == 1 && controller.isReady() && controller.players() == "0/6"
                && controller.log().count("MT_MANAGED_READY") >= 2)
            { phase = 2; controller.stop(); }
            else if (!controller.active())
            {
                if (phase == 2 && controller.log().count("MT_MANAGED_SAVE_OK") >= 2
                    && QFileInfo::exists(profile+"/world.mtw")) result = 0;
                loop.quit();
            }
        });
        if (!controller.start(root.absoluteFilePath("tes3mp-server.exe"),root.absolutePath(),args,"127.0.0.1",port))
            return 8;
        poll.start(100);
        loop.exec();
        return result;
    }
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
