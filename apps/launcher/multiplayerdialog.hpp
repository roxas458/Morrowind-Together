#pragma once

#include <QCoreApplication>
#include <QCheckBox>
#include "serverbrowser.hpp"
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSettings>
#include <QSet>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

#include <boost/crc.hpp>
#include <components/openmw-mp/ServerAddress.hpp>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace Launcher::Multiplayer
{
    inline bool validName(const QString& name)
    {
        if (name.isEmpty() || name.toUtf8().size() > 32) return false;
        for (auto c : name)
            if (c.unicode() < 32 || c.unicode() > 126 || c == QLatin1Char('#')) return false;
        return true;
    }

    inline QByteArray readFile(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot read profile file");
        const auto data = file.readAll();
        if (file.error() != QFileDevice::NoError) throw std::runtime_error("Profile read failed");
        return data;
    }

    inline void createFile(const QString& path, const QByteArray& data)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            || file.write(data) != data.size() || !file.flush())
            throw std::runtime_error("Cannot create profile file; existing files are never overwritten");
    }

    struct Profile
    {
        QString directory;
        QString identity;
    };

    inline QByteArray contentManifest(const QStringList& paths, QByteArray& script)
    {
        QJsonArray entries;
        QSet<QString> seen;
        script = "function OnRequestDataFileList()\n";
        for (const auto& path : paths)
        {
            const QString name = QFileInfo(path).fileName();
            if (name == QStringLiteral("builtin.omwscripts")) continue;
            if (name.isEmpty() || name.size() > 256 || seen.contains(name.toCaseFolded()))
                throw std::runtime_error("Missing or duplicate content file");
            for (auto ch : name)
                if (ch.unicode() < 32 || ch.unicode() > 126 || ch == QLatin1Char('"') || ch == QLatin1Char('\\'))
                    throw std::runtime_error("Unsupported content filename; use ASCII filenames");
            seen.insert(name.toCaseFolded());
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot read selected content file");
            boost::crc_32_type crc;
            while (!file.atEnd())
            {
                const auto block = file.read(65536);
                if (block.isEmpty() || file.error() != QFileDevice::NoError)
                    throw std::runtime_error("Content checksum read failed");
                crc.process_bytes(block.constData(), static_cast<std::size_t>(block.size()));
            }
            const auto sum = crc.checksum();
            entries.append(QJsonArray{name, static_cast<double>(sum)});
            script += "    tes3mp.AddDataFileRequirement(\"" + name.toUtf8() + "\", \"" + QByteArray::number(sum) + "\")\n";
        }
        if (entries.isEmpty() || entries.size() > 1000) throw std::runtime_error("Select 1-1000 game content files first");
        return QJsonDocument(entries).toJson(QJsonDocument::Compact);
    }

    inline QByteArray contentIdentity(const QByteArray& manifest)
    {
        return "mt-" + QCryptographicHash::hash(manifest, QCryptographicHash::Sha256).toHex();
    }

    inline Profile prepareProfile(const QDir& root, const QStringList& paths, const QString& address, int port)
    {
        if (!mwmp::validServerAddress(address.toStdString()) || port < 1 || port > 65535)
            throw std::runtime_error("Invalid IPv4 address or port");
        QByteArray script;
        const QByteArray manifest = contentManifest(paths, script);
        const QByteArray identity = contentIdentity(manifest);
        const QByteArray key = QCryptographicHash::hash(identity + ":" + address.toUtf8() + ":" + QByteArray::number(port),
            QCryptographicHash::Sha256).toHex().left(24);
        const QString relative = QStringLiteral("mt-host-") + QString::fromLatin1(key);
        const QString directory = root.absoluteFilePath(relative);
        const QByteArray config = "[General]\nlocalAddress = " + address.toUtf8() + "\nport = " + QByteArray::number(port)
            + "\nmaximumPlayers = 4\nhostname = Morrowind Together private test\nlogLevel = 1\npassword =\n"
            "[Plugins]\nhome = ./" + relative.toUtf8() + "/server\nplugins = local.lua\n"
            "[MasterServer]\nenabled = false\naddress = localhost\nport = 25561\nrate = 10000\n";
        script += "end\nfunction OnServerPostInit()\n    tes3mp.LogMessage(1, \"MT_LOCAL_SERVER_READY\")\nend\n";
        if (QFileInfo::exists(directory))
        {
            if (readFile(directory + "/manifest.json") != manifest + "\n"
                || readFile(directory + "/server.cfg") != config
                || readFile(directory + "/server/scripts/local.lua") != script)
                throw std::runtime_error("Existing profile differs; no files were overwritten");
        }
        else
        {
            if (!root.mkdir(relative) || !QDir(directory).mkpath("server/scripts") || !QDir(directory).mkpath("server/data"))
                throw std::runtime_error("Cannot create server profile directory");
            createFile(directory + "/manifest.json", manifest + "\n");
            createFile(directory + "/server.cfg", config);
            createFile(directory + "/server/scripts/local.lua", script);
        }
        return {directory, QString::fromLatin1(identity)};
    }

    inline QStringList clientArguments(const QString& address, int port, const QString& name, const QDir& root)
    {
        return {QStringLiteral("--mt-server-address"), address, QStringLiteral("--mt-session-port"), QString::number(port),
            QStringLiteral("--mt-player-name"), name, QStringLiteral("--resources"), root.absoluteFilePath("resources")};
    }

    inline void showDialog(QWidget* parent, const QStringList& paths, bool smokeTest = false)
    {
        const QDir root(QCoreApplication::applicationDirPath());
        QSettings prefs(root.absoluteFilePath("mt-launcher.ini"), QSettings::IniFormat);
        QDialog dialog(parent);
        dialog.setWindowTitle(QObject::tr("Morrowind Together - Multiplayer"));
        QVBoxLayout layout(&dialog);
        QLabel intro(QObject::tr("Use the selected OpenMW content profile. Connect only to a trusted private LAN or VPN."));
        intro.setWordWrap(true);
        layout.addWidget(&intro);
        QFormLayout form;
        QLineEdit name(prefs.value("name", "Player").toString());
        QLineEdit address(prefs.value("address", "127.0.0.1").toString());
        QSpinBox port;
        port.setRange(1, 65535);
        port.setValue(prefs.value("port", 25565).toInt());
        form.addRow(QObject::tr("Player name"), &name);
        form.addRow(QObject::tr("Server IPv4"), &address);
        form.addRow(QObject::tr("UDP port"), &port);
        QLineEdit registry(prefs.value("registryAddress", "").toString());
        registry.setPlaceholderText(QObject::tr("Optional private registry IPv4"));
        QSpinBox registryPort;
        registryPort.setRange(1,65535);
        registryPort.setValue(prefs.value("registryPort",25561).toInt());
        QCheckBox discovery(QObject::tr("Advertise this host on the trusted private network"));
        discovery.setChecked(prefs.value("discovery",true).toBool());
        form.addRow(QObject::tr("Registry IPv4"), &registry);
        form.addRow(QObject::tr("Registry port"), &registryPort);
        form.addRow(&discovery);
        layout.addLayout(&form);
        QLabel status(QObject::tr("Start a server on the host PC, then join using its address."));
        status.setWordWrap(true);
        layout.addWidget(&status);
        QPushButton host(QObject::tr("Create / Start Server"));
        QPushButton join(QObject::tr("Join Game / Direct Connect"));
        QPushButton browser(QObject::tr("Browse Servers"));
        QPushButton close(QObject::tr("Close"));
        layout.addWidget(&host);
        layout.addWidget(&browser);
        layout.addWidget(&join);
        layout.addWidget(&close);
        auto validate = [&] {
            if (!mwmp::validServerAddress(address.text().toStdString()) || !validName(name.text()))
            {
                status.setText(QObject::tr("Enter a numeric IPv4 address and a valid ASCII player name (1-32 bytes)."));
                return false;
            }
            prefs.setValue("name", name.text());
            prefs.setValue("address", address.text());
            prefs.setValue("port", port.value());
            prefs.setValue("registryAddress", registry.text());
            prefs.setValue("registryPort", registryPort.value());
            prefs.setValue("discovery", discovery.isChecked());
            prefs.sync();
            return true;
        };
        auto validateRegistry = [&] {
            if (!registry.text().isEmpty() && !mwmp::validServerAddress(registry.text().toStdString()))
            { status.setText(QObject::tr("Invalid private registry IPv4.")); return false; }
            prefs.setValue("registryAddress", registry.text());
            prefs.setValue("registryPort", registryPort.value());
            prefs.sync();
            return true;
        };
        QObject::connect(&browser, &QPushButton::clicked, &dialog, [&] {
            if (!validateRegistry()) return;
            try
            {
                QByteArray script;
                const auto identity = contentIdentity(contentManifest(paths, script));
                browseServers(&dialog, address, port, registry.text(), registryPort.value(), QString::fromLatin1(identity));
            }
            catch (const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        QObject::connect(&host, &QPushButton::clicked, &dialog, [&] {
            if (!validate() || !validateRegistry()) return;
            if (discovery.isChecked() && port.value() == 65535) { status.setText(QObject::tr("Discovery needs a game port below 65535.")); return; }
            if (QMessageBox::question(&dialog, QObject::tr("Start private server"),
                QObject::tr("Start one server for this content profile? Use only your own adapter address and a trusted private network. Do not start a second server on the same save.")) != QMessageBox::Yes) return;
            try
            {
                const auto profile = prepareProfile(root, paths, address.text(), port.value());
                QProcess server;
                server.setProgram(root.absoluteFilePath("tes3mp-server.exe"));
                server.setWorkingDirectory(root.absolutePath());
                QStringList args{"--config", profile.directory + "/server.cfg", "--world-save",
                    profile.directory + "/world.mtw", "--world-save-id", profile.identity};
                if (discovery.isChecked())
                {
                    args << "--mt-discovery";
                    if (!registry.text().isEmpty())
                        args << "--mt-master-address" << registry.text() << "--mt-master-port" << QString::number(registryPort.value());
                }
                server.setArguments(args);
#ifdef Q_OS_WIN
                server.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
                    args->flags &= ~CREATE_NO_WINDOW;
                    args->flags |= CREATE_NEW_CONSOLE;
                    args->startupInfo->dwFlags &= ~STARTF_USESTDHANDLES;
                });
#endif
                if (!server.startDetached()) throw std::runtime_error("Cannot start dedicated server");
                host.setEnabled(false);
                status.setText(QObject::tr("Server process launched. Wait for the network-loop startup message in its console, then click Join Game. Stop the server normally before backing up saves."));
            }
            catch (const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        QObject::connect(&join, &QPushButton::clicked, &dialog, [&] {
            if (!validate()) return;
            QProcess client;
            client.setProgram(root.absoluteFilePath("tes3mp.exe"));
            client.setWorkingDirectory(root.absolutePath());
            client.setArguments(clientArguments(address.text(), port.value(), name.text(), root));
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("OSG_LIBRARY_PATH", root.absoluteFilePath("osgPlugins-3.6.5"));
            client.setProcessEnvironment(env);
            if (client.startDetached()) dialog.accept();
            else status.setText(QObject::tr("Cannot start game client."));
        });
        QObject::connect(&close, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (smokeTest) QTimer::singleShot(0, &dialog, &QDialog::reject);
        dialog.exec();
    }

    inline int selfTest()
    {
        try
        {
            QTemporaryDir temp;
            if (!temp.isValid()) return 1;
            QDir root(temp.path());
            const QString fixture = root.absoluteFilePath("MT-launcher.esm");
            createFile(fixture, "123456789");
            const auto p = prepareProfile(root, {fixture}, "127.0.0.1", 25565);
            if (!readFile(p.directory + "/manifest.json").contains("3421780262")) return 2;
            createFile(p.directory + "/world.mtw", "save sentinel");
            const auto repeat = prepareProfile(root, {fixture}, "127.0.0.1", 25565);
            if (p.directory != repeat.directory || readFile(p.directory + "/world.mtw") != "save sentinel") return 3;
            const auto args = clientArguments("26.1.2.3", 25565, "Guest", root);
            if (args.value(1) != "26.1.2.3" || args.value(3) != "25565" || args.value(5) != "Guest") return 4;
            if (mwmp::validServerAddress("0.0.0.0") || validName("bad#name")) return 5;
            showDialog(nullptr, {fixture}, true);
            return 0;
        }
        catch (...) { return 6; }
    }
}
