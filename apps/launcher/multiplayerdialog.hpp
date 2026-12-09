#pragma once

#include <QCoreApplication>
#include <QCheckBox>
#include "serverbrowser.hpp"
#include "managedserver.hpp"
#include "modmanager.hpp"
#include "serverprofiles.hpp"
#include <QPlainTextEdit>
#include <QFileDialog>
#include <QSaveFile>
#include <QScrollBar>
#include <QGroupBox>
#include <QHBoxLayout>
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

    inline bool validHostname(const QString& name)
    {
        if (name.trimmed().isEmpty() || name.toUtf8().size() > 100) return false;
        for (auto c : name) if (c.unicode() < 32 || c.unicode() > 126) return false;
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
        QString contentId;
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

    inline Profile prepareProfile(const QDir& root, const QStringList& paths, const QString& address, int port,
        const QString& namedId = {}, bool create = true)
    {
        if (!mwmp::validServerAddress(address.toStdString()) || port < 1 || port > 65535)
            throw std::runtime_error("Invalid IPv4 address or port");
        QByteArray script;
        const QByteArray manifest = contentManifest(paths, script);
        const QByteArray identity = contentIdentity(manifest);
        const QByteArray key = QCryptographicHash::hash(identity + ":" + address.toUtf8() + ":" + QByteArray::number(port),
            QCryptographicHash::Sha256).toHex().left(24);
        const QString relative = namedId.isEmpty() ? QStringLiteral("mt-host-") + QString::fromLatin1(key)
            : QFileInfo(namedProfileDirectory(root,namedId)).fileName();
        const QString directory = root.absoluteFilePath(relative);
        if (QFileInfo(directory).isSymLink()) throw std::runtime_error("Symbolic profile directory not supported");
        const auto configAddress = namedId.isEmpty() ? address.toUtf8() : QByteArray("127.0.0.1");
        const int configPort = namedId.isEmpty() ? port : 25565;
        const QByteArray config = "[General]\nlocalAddress = " + configAddress + "\nport = " + QByteArray::number(configPort)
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
            if (!create) throw std::runtime_error("Server profile has not been created yet");
            if (!root.mkdir(relative) || !QDir(directory).mkpath("server/scripts") || !QDir(directory).mkpath("server/data"))
                throw std::runtime_error("Cannot create server profile directory");
            createFile(directory + "/manifest.json", manifest + "\n");
            createFile(directory + "/server.cfg", config);
            createFile(directory + "/server/scripts/local.lua", script);
        }
        const auto contentId=QString::fromLatin1(identity);
        return {directory, namedId.isEmpty()?contentId:namedWorldIdentity(namedId,contentId),contentId};
    }

    inline QStringList clientArguments(const QString& address, int port, const QString& name, const QDir& root)
    {
        return {QStringLiteral("--mt-server-address"), address, QStringLiteral("--mt-session-port"), QString::number(port),
            QStringLiteral("--mt-player-name"), name, QStringLiteral("--resources"), root.absoluteFilePath("resources")};
    }

    inline bool showDialog(QWidget* parent, const QStringList& paths, bool smokeTest = false,
        const QString& profileName = {})
    {
        const QDir root(QCoreApplication::applicationDirPath());
        QSettings prefs(root.absoluteFilePath("mt-launcher.ini"), QSettings::IniFormat);
        QDialog dialog(parent);
        dialog.setWindowTitle(QObject::tr("Morrowind Together - Multiplayer"));
        dialog.resize(700, 740);
        auto& controller = managedServer();
        QVBoxLayout layout(&dialog);
        QLabel intro(QObject::tr("Use the selected OpenMW content profile. Connect only to a trusted private LAN or VPN."));
        intro.setWordWrap(true);
        layout.addWidget(&intro);
        QLabel profileLabel(QObject::tr("Current OpenMW content profile: %1").arg(profileName));
        profileLabel.setWordWrap(true);
        layout.addWidget(&profileLabel);
        QHBoxLayout modButtons;
        QPushButton modManager(QObject::tr("Multiplayer Mod Manager")), editMods(QObject::tr("Edit mods / profiles in Data Files"));
        modButtons.addWidget(&modManager); modButtons.addWidget(&editMods);
        layout.addLayout(&modButtons);
        QObject::connect(&editMods,&QPushButton::clicked,&dialog,[&] { dialog.done(2); });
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
        form.addRow(QObject::tr("Registry IPv4"), &registry);
        form.addRow(QObject::tr("Registry port"), &registryPort);
        layout.addLayout(&form);
        QGroupBox hostGroup(QObject::tr("Host a private server"));
        QFormLayout hostForm(&hostGroup);
        QCheckBox discovery(QObject::tr("Advertise this host on the trusted private network"));
        discovery.setChecked(prefs.value("discovery",true).toBool());
        QLineEdit hostAddress(prefs.value("hostAddress", "127.0.0.1").toString());
        QSpinBox hostPort; hostPort.setRange(1,65535);
        hostPort.setValue(prefs.value("hostPort",25565).toInt());
        QLineEdit hostname(prefs.value("hostname","Morrowind Together private test").toString());
        hostname.setMaxLength(100);
        QSpinBox capacity; capacity.setRange(1,64);
        capacity.setValue(prefs.value("capacity",4).toInt());
        QComboBox worlds;
        worlds.addItem(QObject::tr("Legacy / automatic world"),QString());
        QPushButton newWorld(QObject::tr("New world")), saveWorld(QObject::tr("Save profile settings"));
        QPushButton backupWorld(QObject::tr("Back up world")), restoreWorld(QObject::tr("Restore backup"));
        QHBoxLayout worldActions;
        worldActions.addWidget(&newWorld); worldActions.addWidget(&saveWorld);
        QHBoxLayout snapshotActions;
        snapshotActions.addWidget(&backupWorld); snapshotActions.addWidget(&restoreWorld);
        QLabel worldInfo;
        worldInfo.setWordWrap(true);
        hostForm.addRow(QObject::tr("Server profile"),&worlds);
        hostForm.addRow(&worldActions);
        hostForm.addRow(&snapshotActions);
        hostForm.addRow(&worldInfo);
        hostForm.addRow(QObject::tr("Server name"), &hostname);
        hostForm.addRow(QObject::tr("Host adapter IPv4"), &hostAddress);
        hostForm.addRow(QObject::tr("Host UDP port"), &hostPort);
        hostForm.addRow(QObject::tr("Maximum players"), &capacity);
        hostForm.addRow(&discovery);
        layout.addWidget(&hostGroup);
        QLabel status(QObject::tr("Start a server on the host PC, then join using its address."));
        status.setWordWrap(true);
        layout.addWidget(&status);
        QPushButton host(QObject::tr("Create / Start Server"));
        QPushButton join(QObject::tr("Join Game / Direct Connect"));
        QPushButton browser(QObject::tr("Browse Servers"));
        QPushButton close(QObject::tr("Close"));
        QPushButton stop(QObject::tr("Stop & Save")), restart(QObject::tr("Restart")), own(QObject::tr("Join My Server"));
        QHBoxLayout serverButtons;
        serverButtons.addWidget(&host);
        serverButtons.addWidget(&stop);
        serverButtons.addWidget(&restart);
        serverButtons.addWidget(&own);
        layout.addLayout(&serverButtons);
        QLabel serverState;
        serverState.setWordWrap(true);
        layout.addWidget(&serverState);
        QPlainTextEdit logs;
        logs.setReadOnly(true);
        logs.setPlaceholderText(QObject::tr("Server log will appear here"));
        logs.setMinimumHeight(140);
        layout.addWidget(&logs,1);
        QPushButton exportLog(QObject::tr("Export server log"));
        layout.addWidget(&exportLog);
        QObject::connect(&exportLog,&QPushButton::clicked,&dialog,[&] {
            const auto path = QFileDialog::getSaveFileName(&dialog,QObject::tr("Export recent server log"),
                root.absoluteFilePath("mt-server-log.txt"),QObject::tr("Text files (*.txt)"));
            if (path.isEmpty()) return;
            QSaveFile file(path);
            const auto output = controller.log().toUtf8();
            if (!file.open(QIODevice::WriteOnly) || file.write(output) != output.size() || !file.commit())
                status.setText(QObject::tr("Could not export server log."));
            else status.setText(QObject::tr("Recent server log exported."));
        });
        layout.addWidget(&browser);
        layout.addWidget(&join);
        layout.addWidget(&close);
        auto readSelection = [&] {
            const auto id=worlds.currentData().toString();
            if (id.isEmpty())
            {
                hostname.setText(prefs.value("hostname","Morrowind Together private test").toString());
                hostAddress.setText(prefs.value("hostAddress","127.0.0.1").toString());
                hostPort.setValue(prefs.value("hostPort",25565).toInt());
                capacity.setValue(prefs.value("capacity",4).toInt());
                registry.setText(prefs.value("registryAddress","").toString());
                registryPort.setValue(prefs.value("registryPort",25561).toInt());
                discovery.setChecked(prefs.value("discovery",true).toBool());
                worldInfo.setText(QObject::tr("Legacy: world selected by content, address and port."));
            }
            else
            {
                try
                {
                    const auto p=readServerProfile(root,id);
                    hostname.setText(p.hostname); hostAddress.setText(p.address);
                    hostPort.setValue(p.port); capacity.setValue(p.capacity);
                    registry.setText(p.registry); registryPort.setValue(p.registryPort);
                    discovery.setChecked(p.discovery);
                    worldInfo.setText(QObject::tr("World: %1 | Bound OpenMW content profile: %2").arg(p.label,p.contentProfile));
                }
                catch(const std::exception& e) { worldInfo.setText(QString::fromUtf8(e.what())); }
            }
            prefs.setValue("serverProfile",id);
            prefs.sync();
        };
        auto refreshWorlds=[&](const QString& id) {
            worlds.blockSignals(true);
            worlds.clear();
            worlds.addItem(QObject::tr("Legacy / automatic world"),QString());
            for (const auto& p:listServerProfiles(root)) worlds.addItem(p.label+" ["+p.id.left(8)+"]",p.id);
            worlds.setCurrentIndex(qMax(0,worlds.findData(id)));
            worlds.blockSignals(false);
            readSelection();
        };
        auto captureSettings=[&](const QString& id,const QString& label,const QString& contentId,const QString& contentName) {
            ServerProfileSettings p;
            p.id=id; p.label=label; p.contentId=contentId; p.contentProfile=contentName;
            p.hostname=hostname.text(); p.address=hostAddress.text(); p.port=hostPort.value();
            p.capacity=capacity.value(); p.registry=registry.text(); p.registryPort=registryPort.value();
            p.discovery=discovery.isChecked();
            if (!validProfileSettings(p)) throw std::runtime_error("Invalid server profile fields");
            return p;
        };
        refreshWorlds(prefs.value("serverProfile","").toString());
        QObject::connect(&worlds,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[&](int) { readSelection(); });
        QObject::connect(&newWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            bool ok=false;
            const auto label=QInputDialog::getText(&dialog,QObject::tr("Create independent world"),
                QObject::tr("Profile name"),QLineEdit::Normal,{},&ok).trimmed();
            if (!ok || label.isEmpty()) return;
            try
            {
                QByteArray script;
                const auto manifest=contentManifest(paths,script);
                const auto id=newWorldId();
                const auto p=captureSettings(id,label,QString::fromLatin1(contentIdentity(manifest)),profileName);
                if (QFileInfo::exists(namedProfileDirectory(root,id))) throw std::runtime_error("Profile already exists");
                prepareProfile(root,paths,p.address,p.port,id);
                writeServerProfile(root,p);
                refreshWorlds(id);
                status.setText(QObject::tr("Independent world created. Start Server to initialize its save."));
            }
            catch(const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        auto saveSettingsForWorld=[&](bool rename) {
            const auto id=worlds.currentData().toString();
            if (id.isEmpty()) return false;
            const auto old=readServerProfile(root,id);
            auto label=old.label;
            if (rename)
            {
                bool ok=false;
                label=QInputDialog::getText(&dialog,QObject::tr("Save server profile"),
                    QObject::tr("Profile name"),QLineEdit::Normal,label,&ok).trimmed();
                if (!ok) return false;
            }
            writeServerProfile(root,captureSettings(id,label,old.contentId,old.contentProfile));
            if (rename) refreshWorlds(id);
            return true;
        };
        QObject::connect(&saveWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try { if (saveSettingsForWorld(true)) status.setText(QObject::tr("Profile settings saved.")); }
            catch(const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        auto selectedWorld=[&]() -> Profile {
            const auto id=worlds.currentData().toString();
            if (id.isEmpty()) return prepareProfile(root,paths,hostAddress.text(),hostPort.value(),{},false);
            const auto p=readServerProfile(root,id);
            const auto dir=namedProfileDirectory(root,id);
            const auto manifest=readFile(dir+"/manifest.json").trimmed();
            parseManifest(manifest);
            if (QString::fromLatin1(contentIdentity(manifest))!=p.contentId)
                throw std::runtime_error("Stored profile manifest does not match its identity");
            return {dir,namedWorldIdentity(id,p.contentId),p.contentId};
        };
        QObject::connect(&backupWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try
            {
                const auto p=selectedWorld();
                const auto id=newWorldId();
                runSnapshotOperation(&dialog,root,{"--mt-world-backup",p.directory+"/world.mtw",p.identity,id});
                status.setText(QObject::tr("Verified backup created: %1").arg(id));
            }
            catch(const std::exception& e) { QMessageBox::warning(&dialog,QObject::tr("Backup failed"),QString::fromUtf8(e.what())); }
        });
        QObject::connect(&restoreWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try
            {
                const auto p=selectedWorld();
                const auto ids=snapshotIds(p.directory);
                if (ids.isEmpty()) { status.setText(QObject::tr("No backups for this world.")); return; }
                QStringList labels;
                for (const auto& id:ids) labels << QFileInfo(p.directory+"/backups/"+id+"/snapshot.mtw").lastModified()
                    .toLocalTime().toString(Qt::ISODate)+" | "+id;
                bool ok=false;
                const auto item=QInputDialog::getItem(&dialog,QObject::tr("Restore this world"),
                    QObject::tr("Select a backup"),labels,0,false,&ok);
                if (!ok || !labels.contains(item)) return;
                if (QMessageBox::question(&dialog,QObject::tr("Confirm restore"),
                    QObject::tr("Replace the selected world's current state with this backup? Existing generations will be archived first."))
                    !=QMessageBox::Yes) return;
                const auto safety=newWorldId();
                runSnapshotOperation(&dialog,root,{"--mt-world-restore",p.directory+"/world.mtw",p.identity,
                    ids[labels.indexOf(item)],safety});
                status.setText(QObject::tr("World restored. Pre-restore archive: %1").arg(safety));
            }
            catch(const std::exception& e) { QMessageBox::warning(&dialog,QObject::tr("Restore failed"),QString::fromUtf8(e.what())); }
        });
        auto validate = [&] {
            if (!mwmp::validServerAddress(address.text().toStdString()) || !validName(name.text()))
            {
                status.setText(QObject::tr("Enter a numeric IPv4 address and a valid ASCII player name (1-32 bytes)."));
                return false;
            }
            prefs.setValue("name", name.text());
            prefs.setValue("address", address.text());
            prefs.setValue("port", port.value());
            if (worlds.currentData().toString().isEmpty())
            {
                prefs.setValue("registryAddress", registry.text());
                prefs.setValue("registryPort", registryPort.value());
                prefs.setValue("discovery", discovery.isChecked());
            }
            prefs.sync();
            return true;
        };
        auto validateRegistry = [&] {
            if (!registry.text().isEmpty() && !mwmp::validServerAddress(registry.text().toStdString()))
            { status.setText(QObject::tr("Invalid private registry IPv4.")); return false; }
            if (worlds.currentData().toString().isEmpty())
            {
                prefs.setValue("registryAddress", registry.text());
                prefs.setValue("registryPort", registryPort.value());
                prefs.sync();
            }
            return true;
        };
        QObject::connect(&modManager,&QPushButton::clicked,&dialog,[&] {
            try
            {
                QByteArray script;
                showModManager(&dialog,contentManifest(paths,script),address.text(),port.value(),profileName);
            }
            catch(const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        QObject::connect(&browser, &QPushButton::clicked, &dialog, [&] {
            if (!validateRegistry()) return;
            try
            {
                QByteArray script;
                const auto manifest=contentManifest(paths,script);
                const auto identity = contentIdentity(manifest);
                browseServers(&dialog, address, port, registry.text(), registryPort.value(), QString::fromLatin1(identity),false,
                    [&](QWidget* browserWindow,const QString& ip,int p) { showModManager(browserWindow,manifest,ip,p,profileName,true); });
            }
            catch (const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        QObject::connect(&host, &QPushButton::clicked, &dialog, [&] {
            if (controller.active() || !validateRegistry()) return;
            if (!mwmp::validServerAddress(hostAddress.text().toStdString()) || !validHostname(hostname.text()))
            { status.setText(QObject::tr("Enter your adapter IPv4 and a valid ASCII server name (1-100 bytes).")); return; }
            if (discovery.isChecked() && hostPort.value() == 65535) { status.setText(QObject::tr("Discovery needs a game port below 65535.")); return; }
            if (QMessageBox::question(&dialog, QObject::tr("Start private server"),
                QObject::tr("Start one server for this content profile? Use only your own adapter address and a trusted private network. Do not start a second server on the same save.")) != QMessageBox::Yes) return;
            try
            {
                const auto id=worlds.currentData().toString();
                if (!id.isEmpty())
                {
                    const auto stored=readServerProfile(root,id);
                    QByteArray script;
                    if (QString::fromLatin1(contentIdentity(contentManifest(paths,script)))!=stored.contentId)
                        throw std::runtime_error("Selected OpenMW content differs from this world. Switch Data Files profile or create a new world.");
                    saveSettingsForWorld(false);
                }
                const auto profile = prepareProfile(root, paths, hostAddress.text(), hostPort.value(),id,id.isEmpty());
                if (id.isEmpty())
                {
                    prefs.setValue("hostAddress",hostAddress.text());
                    prefs.setValue("hostPort",hostPort.value());
                    prefs.setValue("hostname",hostname.text());
                    prefs.setValue("capacity",capacity.value());
                    prefs.setValue("discovery",discovery.isChecked());
                }
                prefs.sync();
                QStringList args{"--config", profile.directory + "/server.cfg", "--world-save",
                    profile.directory + "/world.mtw", "--world-save-id", profile.identity,
                    "--mt-managed", "--headless", "--no-logs", "--mt-hostname", hostname.text(),
                    "--mt-max-players", QString::number(capacity.value())};
                if (!id.isEmpty())
                    args << "--mt-bind-address" << hostAddress.text() << "--mt-bind-port" << QString::number(hostPort.value())
                         << "--mt-content-id" << profile.contentId;
                if (discovery.isChecked())
                {
                    args << "--mt-discovery";
                    if (!registry.text().isEmpty())
                        args << "--mt-master-address" << registry.text() << "--mt-master-port" << QString::number(registryPort.value());
                }
                if (!controller.start(root.absoluteFilePath("tes3mp-server.exe"),root.absolutePath(),args,
                    hostAddress.text(),hostPort.value())) throw std::runtime_error("Server already running");
                status.setText(QObject::tr("Starting managed server. Join My Server becomes available after native readiness."));
            }
            catch (const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        auto joinGame = [&] {
            if (!validate()) return;
            if (controller.active() && address.text() == controller.address() && port.value() == controller.port() && !controller.isReady())
            { status.setText(QObject::tr("Your server is not ready yet.")); return; }
            try
            {
                QByteArray script;
                const auto manifest=contentManifest(paths,script);
                const auto local=parseManifest(manifest);
                const auto remote=fetchServerMods(&dialog,address.text(),port.value());
                if (remote.cancelled) return;
                if (remote.complete && (!remote.buildMatches || (remote.enforced && !modsMatch(local,remote.entries))))
                {
                    status.setText(QObject::tr("Server build or ordered mod requirements do not match. Open Mod Manager for details."));
                    showModManager(&dialog,manifest,address.text(),port.value(),profileName,true);
                    return;
                }
                if (!remote.complete || !remote.enforced)
                {
                    if (QMessageBox::question(&dialog,QObject::tr("Content compatibility unverified"),
                        QObject::tr("A complete enforced mod check is unavailable. Continue using the game's own connection checks?"))
                        !=QMessageBox::Yes) return;
                }
            }
            catch(const std::exception& e) { status.setText(QString::fromUtf8(e.what())); return; }
            QProcess client;
            client.setProgram(root.absoluteFilePath("tes3mp.exe"));
            client.setWorkingDirectory(root.absolutePath());
            client.setArguments(clientArguments(address.text(), port.value(), name.text(), root));
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("OSG_LIBRARY_PATH", root.absoluteFilePath("osgPlugins-3.6.5"));
            client.setProcessEnvironment(env);
            if (client.startDetached()) dialog.accept();
            else status.setText(QObject::tr("Cannot start game client."));
        };
        QObject::connect(&join, &QPushButton::clicked, &dialog, joinGame);
        QObject::connect(&own, &QPushButton::clicked, &dialog, [&] {
            if (!controller.isReady()) return;
            address.setText(controller.address()); port.setValue(controller.port());
            joinGame();
        });
        QObject::connect(&stop, &QPushButton::clicked, &dialog, [&] { controller.stop(); });
        QObject::connect(&restart, &QPushButton::clicked, &dialog, [&] { controller.stop(true); });
        auto updateServer = [&] {
            const bool active = controller.active();
            host.setEnabled(!active);
            hostGroup.setEnabled(!active);
            saveWorld.setEnabled(!active && !worlds.currentData().toString().isEmpty());
            editMods.setEnabled(!active);
            registry.setEnabled(!active); registryPort.setEnabled(!active);
            stop.setEnabled(active && !controller.isStopping());
            restart.setEnabled(controller.isReady());
            own.setEnabled(controller.isReady());
            serverState.setText(QObject::tr("Server: %1 | Players: %2 | Endpoint: %3:%4")
                .arg(controller.status(),controller.players(),controller.address()).arg(controller.port()));
            const auto output = controller.log();
            if (logs.toPlainText() != output)
            {
                auto* scrollbar = logs.verticalScrollBar();
                const bool atEnd = scrollbar->value() == scrollbar->maximum();
                const int old = scrollbar->value();
                logs.setPlainText(output);
                scrollbar->setValue(atEnd ? scrollbar->maximum() : old);
            }
        };
        QTimer serverTimer;
        QObject::connect(&serverTimer,&QTimer::timeout,&dialog,updateServer);
        serverTimer.start(250);
        updateServer();
        QObject::connect(&close, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (smokeTest) QTimer::singleShot(0, &dialog, &QDialog::reject);
        return dialog.exec() == 2;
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
            const auto idA=newWorldId(), idB=newWorldId();
            const auto a=prepareProfile(root,{fixture},"127.0.0.1",25565,idA);
            const auto b=prepareProfile(root,{fixture},"127.0.0.1",25565,idB);
            const auto moved=prepareProfile(root,{fixture},"127.0.0.1",25575,idA,false);
            if (a.identity==b.identity || a.contentId!=b.contentId || a.directory==b.directory
                || a.identity!=moved.identity || a.directory!=moved.directory || a.contentId!=p.contentId) return 15;
            ServerProfileSettings saved;
            saved.id=idA; saved.label="Test world"; saved.contentProfile="Fixture"; saved.contentId=a.contentId;
            saved.hostname="Test host"; saved.address="127.0.0.1";
            writeServerProfile(root,saved);
            saved.port=25575; writeServerProfile(root,saved);
            if (readServerProfile(root,idA).port!=25575 || listServerProfiles(root).size()!=1) return 16;
            const auto args = clientArguments("26.1.2.3", 25565, "Guest", root);
            if (args.value(1) != "26.1.2.3" || args.value(3) != "25565" || args.value(5) != "Guest") return 4;
            if (mwmp::validServerAddress("0.0.0.0") || validName("bad#name") || !validHostname("Private server")
                || validHostname(" ") || validHostname("bad\nname")) return 5;
            const auto modA=parseManifest("[[\"A.esm\",1],[\"B.esp\",4294967295]]");
            const auto modB=parseManifest("[[\"a.esm\",1],[\"B.esp\",4294967295]]");
            if (!modsMatch(modA,modB) || modsMatch(modA,parseManifest("[[\"B.esp\",4294967295],[\"A.esm\",1]]"))
                || modsMatch(modA,parseManifest("[[\"A.esm\",2],[\"B.esp\",4294967295]]"))
                || modsMatch(modA,parseManifest("[[\"A.esm\",1]]"))
                || modsMatch(modA,parseManifest("[[\"A.esm\",1],[\"C.esp\",2]]"))) return 10;
            bool rejected=false;
            try { parseManifest("[[\"A.esm\",1],[\"a.esm\",2]]"); }
            catch(const std::exception&) { rejected=true; }
            if (!rejected) return 11;
            rejected=false;
            try { parseManifest("[[\"../bad.esm\",1]]"); }
            catch(const std::exception&) { rejected=true; }
            if (!rejected) return 12;
            showDialog(nullptr, {fixture}, true);
            return 0;
        }
        catch (...) { return 6; }
    }
}
