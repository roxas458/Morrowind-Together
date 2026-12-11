#pragma once
#include <memory>

#include <QCoreApplication>
#include <QCheckBox>
#include "serverbrowser.hpp"
#include "managedserver.hpp"
#include "modmanager.hpp"
#include "serverprofiles.hpp"
#include "mtappearance.hpp"
#include <QTabWidget>
#include <QGridLayout>
#include <QScrollArea>
#include <QListWidget>
#include <QGuiApplication>
#include <QClipboard>
#include <QScreen>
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
        const QString& profileName = {}, const QString& languageOverride = {})
    {
        // Never open or write the real game's profile settings during a smoke test.
        std::unique_ptr<QTemporaryDir> testRoot;
        if (smokeTest)
        {
            testRoot = std::make_unique<QTemporaryDir>();
            if (!testRoot->isValid()) throw std::runtime_error("Cannot create isolated launcher test directory");
        }
        const QDir root(smokeTest ? testRoot->path() : QCoreApplication::applicationDirPath());
        QSettings prefs(root.absoluteFilePath("mt-launcher.ini"), QSettings::IniFormat);
        activeLanguage()=languageOverride.isEmpty()?configuredLanguage():languageOverride;
        QDialog dialog(parent);
        dialog.setWindowTitle(mtTr("Morrowind Together - Multiplayer"));
        applyMorrowindStyle(dialog);
        const auto available=dialog.screen()->availableGeometry().size();
        dialog.resize(qMin(960,available.width()-60),qMin(690,available.height()-70));
        auto& controller = managedServer();
        QVBoxLayout layout(&dialog);
        layout.setContentsMargins(18,16,18,14);
        layout.setSpacing(10);
        QHBoxLayout heading;
        QVBoxLayout brand;
        QLabel eyebrow(QStringLiteral("OPENMW  /  TES3MP   •   1.0.0-rc2.11"));
        eyebrow.setObjectName("mtEyebrow");
        QLabel title(QStringLiteral("Morrowind Together"));
        title.setObjectName("mtTitle");
        brand.addWidget(&eyebrow); brand.addWidget(&title);
        heading.addLayout(&brand,1);
        QVBoxLayout languageBox;
        QLabel languageLabel(mtTr("Language"));
        QComboBox language;
        language.addItem(QStringLiteral("English"),"en");
        language.addItem(QString::fromUtf8("Русский"),"ru");
        language.setCurrentIndex(activeLanguage()=="ru"?1:0);
        languageBox.addWidget(&languageLabel); languageBox.addWidget(&language);
        heading.addLayout(&languageBox);
        layout.addLayout(&heading);
        QLabel intro(mtTr("Use the selected OpenMW content profile. Connect only to a trusted private LAN or VPN."));
        intro.setWordWrap(true);
        layout.addWidget(&intro);
        QLabel profileLabel(mtTr("Current OpenMW content profile: %1").arg(profileName));
        profileLabel.setWordWrap(true);
        profileLabel.setObjectName("mtMuted");
        layout.addWidget(&profileLabel);
        QTabWidget tabs;
        tabs.setUsesScrollButtons(true);
        layout.addWidget(&tabs,1);
        // Scrollable pages keep all operations reachable on smaller screens.
        auto addPage=[&](const QString& name) {
            auto* area=new QScrollArea(&tabs);
            auto* page=new QWidget;
            page->setObjectName("mtPage");
            auto* pageLayout=new QVBoxLayout(page);
            pageLayout->setContentsMargins(14,12,14,12);
            pageLayout->setSpacing(10);
            area->setWidget(page);
            area->setWidgetResizable(true);
            tabs.addTab(area,name);
            return pageLayout;
        };
        auto* joinPage=addPage(mtTr("Join"));
        auto* hostPage=addPage(mtTr("Host"));
        auto* modsPage=addPage(mtTr("Mods"));
        auto* savesPage=addPage(mtTr("Saves"));
        auto* logsPage=addPage(mtTr("Logs"));
        auto* networkPage=addPage(mtTr("Network"));
        auto pageHint=[&](QVBoxLayout* page,const QString& text) {
            auto* label=new QLabel(text);
            label->setWordWrap(true); label->setObjectName("mtMuted"); page->addWidget(label);
        };
        pageHint(joinPage,mtTr("Choose a server or enter your friend's IPv4. Both players need the same build and content."));
        pageHint(hostPage,mtTr("Select a named world or create a new one. The local OpenMW content profile is used for hosting."));
        pageHint(modsPage,mtTr("Manage active mods and compare required files before joining."));
        pageHint(savesPage,mtTr("Stop the server before creating or restoring a backup."));
        pageHint(savesPage,mtTr("World backups do not include client character saves."));
        pageHint(networkPage,mtTr("Private discovery settings"));
        QHBoxLayout modButtons;
        QPushButton modManager(mtTr("Multiplayer Mod Manager")), editMods(mtTr("Edit mods / profiles in Data Files"));
        modButtons.addWidget(&modManager); modButtons.addWidget(&editMods);
        modsPage->addLayout(&modButtons);
        QTableWidget localFiles(0,2);
        localFiles.setHorizontalHeaderLabels({mtTr("Local order"),mtTr("Content file")});
        localFiles.setEditTriggers(QAbstractItemView::NoEditTriggers);
        localFiles.setAlternatingRowColors(true);
        localFiles.horizontalHeader()->setStretchLastSection(true);
        int fileOrder=0;
        for (const auto& path:paths)
        {
            const auto filename=QFileInfo(path).fileName();
            if (filename=="builtin.omwscripts") continue;
            localFiles.insertRow(fileOrder);
            localFiles.setItem(fileOrder,0,new QTableWidgetItem(QString::number(fileOrder+1)));
            localFiles.setItem(fileOrder,1,new QTableWidgetItem(filename));
            ++fileOrder;
        }
        modsPage->addWidget(&localFiles,1);
        QObject::connect(&editMods,&QPushButton::clicked,&dialog,[&] { dialog.done(2); });
        QFormLayout form;
        QLineEdit name(prefs.value("name", "Player").toString());
        QLineEdit address(prefs.value("address", "127.0.0.1").toString());
        QSpinBox port;
        port.setRange(1, 65535);
        port.setValue(prefs.value("port", 25565).toInt());
        form.addRow(mtTr("Player name"), &name);
        form.addRow(mtTr("Server IPv4"), &address);
        form.addRow(mtTr("UDP port"), &port);
        QLineEdit registry(prefs.value("registryAddress", "").toString());
        registry.setPlaceholderText(mtTr("Optional private registry IPv4"));
        QSpinBox registryPort;
        registryPort.setRange(1,65535);
        registryPort.setValue(prefs.value("registryPort",25561).toInt());
        QFormLayout networkForm;
        networkForm.addRow(mtTr("Registry IPv4"), &registry);
        networkForm.addRow(mtTr("Registry port"), &registryPort);
        networkPage->addLayout(&networkForm);
        networkPage->addStretch();
        joinPage->addLayout(&form);
        QPushButton localhost(mtTr("Use this PC"));
        QObject::connect(&localhost,&QPushButton::clicked,&dialog,[&] { address.setText("127.0.0.1"); });
        joinPage->addWidget(&localhost);
        QGroupBox hostGroup(mtTr("Host a private server"));
        QFormLayout hostForm(&hostGroup);
        QCheckBox discovery(mtTr("Advertise this host on the trusted private network"));
        discovery.setChecked(prefs.value("discovery",true).toBool());
        QLineEdit hostAddress(prefs.value("hostAddress", "127.0.0.1").toString());
        QSpinBox hostPort; hostPort.setRange(1,65535);
        hostPort.setValue(prefs.value("hostPort",25565).toInt());
        QLineEdit hostname(prefs.value("hostname","Morrowind Together private test").toString());
        hostname.setMaxLength(100);
        QSpinBox capacity; capacity.setRange(1,64);
        capacity.setValue(prefs.value("capacity",4).toInt());
        QComboBox worlds;
        worlds.addItem(mtTr("Legacy / automatic world"),QString());
        QPushButton newWorld(mtTr("New world")), saveWorld(mtTr("Save profile settings"));
        QPushButton backupWorld(mtTr("Back up world")), restoreWorld(mtTr("Restore backup"));
        QHBoxLayout worldActions;
        worldActions.addWidget(&newWorld); worldActions.addWidget(&saveWorld);
        QHBoxLayout snapshotActions;
        snapshotActions.addWidget(&backupWorld); snapshotActions.addWidget(&restoreWorld);
        QLabel worldInfo;
        worldInfo.setWordWrap(true);
        hostForm.addRow(mtTr("Server profile"),&worlds);
        hostForm.addRow(&worldActions);
        hostForm.addRow(&worldInfo);
        QLabel selectedSaveWorld;
        selectedSaveWorld.setWordWrap(true);
        savesPage->addWidget(&selectedSaveWorld);
        QListWidget backupList;
        savesPage->addWidget(&backupList,1);
        QPushButton refreshBackups(mtTr("Refresh backups"));
        savesPage->addWidget(&refreshBackups);
        savesPage->addLayout(&snapshotActions);
        pageHint(savesPage,mtTr("Select or create a world on the Host tab."));
        hostForm.addRow(mtTr("Server name"), &hostname);
        hostForm.addRow(mtTr("Host adapter IPv4"), &hostAddress);
        QComboBox adapters;
        adapters.addItem(mtTr("Choose local adapter"),QString());
        QSet<QString> adapterAddresses;
        for (const auto& iface:QNetworkInterface::allInterfaces())
            if (iface.flags().testFlag(QNetworkInterface::IsUp))
                for (const auto& entry:iface.addressEntries())
                {
                    if (entry.ip().protocol()!=QAbstractSocket::IPv4Protocol) continue;
                    const auto ip=entry.ip().toString();
                    if (!mwmp::validServerAddress(ip.toStdString()) || adapterAddresses.contains(ip)) continue;
                    adapterAddresses.insert(ip);
                    adapters.addItem(iface.humanReadableName()+"  |  "+ip,ip);
                }
        QObject::connect(&adapters,qOverload<int>(&QComboBox::activated),&dialog,[&](int index) {
            const auto ip=adapters.itemData(index).toString();
            if (!ip.isEmpty()) hostAddress.setText(ip);
            adapters.setCurrentIndex(0);
        });
        hostForm.addRow(&adapters);
        hostForm.addRow(mtTr("Host UDP port"), &hostPort);
        hostForm.addRow(mtTr("Maximum players"), &capacity);
        hostForm.addRow(&discovery);
        hostPage->addWidget(&hostGroup);
        QLabel status(mtTr("Start by choosing Join or Host."));
        status.setWordWrap(true);
        status.setObjectName("mtStatus");
        layout.addWidget(&status);
        QObject::connect(&language,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,[&](int) {
            prefs.setValue("uiLanguage",language.currentData()); prefs.sync();
            status.setText(mtTr("Language saved. Reopen Multiplayer to apply; restart the launcher to update its toolbar."));
        });
        QPushButton host(mtTr("Create / Start Server"));
        QPushButton join(mtTr("Join Game / Direct Connect"));
        QPushButton browser(mtTr("Browse Servers"));
        QPushButton close(mtTr("Close"));
        QPushButton stop(mtTr("Stop & Save")), restart(mtTr("Restart")), own(mtTr("Join My Server"));
        QGridLayout serverButtons;
        serverButtons.addWidget(&host,0,0);
        serverButtons.addWidget(&own,0,1);
        serverButtons.addWidget(&stop,1,0);
        serverButtons.addWidget(&restart,1,1);
        host.setObjectName("mtPrimary"); join.setObjectName("mtPrimary");
        hostPage->addLayout(&serverButtons);
        QPushButton copyHost(mtTr("Copy connection address"));
        hostPage->addWidget(&copyHost);
        QObject::connect(&copyHost,&QPushButton::clicked,&dialog,[&] {
            const auto ip=controller.active()?controller.address():hostAddress.text();
            const auto p=controller.active()?controller.port():hostPort.value();
            QGuiApplication::clipboard()->setText(ip+":"+QString::number(p));
            status.setText(mtTr("Address copied."));
        });
        hostPage->addStretch();
        QLabel serverState;
        serverState.setWordWrap(true);
        serverState.setObjectName("mtStatus");
        layout.addWidget(&serverState);
        QPlainTextEdit logs;
        logs.setReadOnly(true);
        logs.setPlaceholderText(mtTr("Server log will appear here"));
        logs.setMinimumHeight(140);
        logsPage->addWidget(&logs,1);
        QPushButton exportLog(mtTr("Export server log"));
        logsPage->addWidget(&exportLog);
        QObject::connect(&exportLog,&QPushButton::clicked,&dialog,[&] {
            const auto path = QFileDialog::getSaveFileName(&dialog,mtTr("Export recent server log"),
                root.absoluteFilePath("mt-server-log.txt"),mtTr("Text files (*.txt)"));
            if (path.isEmpty()) return;
            QSaveFile file(path);
            const auto output = controller.log().toUtf8();
            if (!file.open(QIODevice::WriteOnly) || file.write(output) != output.size() || !file.commit())
                status.setText(mtTr("Could not export server log."));
            else status.setText(mtTr("Recent server log exported."));
        });
        joinPage->addWidget(&browser);
        joinPage->addWidget(&join);
        joinPage->addStretch();
        QHBoxLayout footer;
        footer.addStretch(); footer.addWidget(&close);
        layout.addLayout(&footer);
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
                worldInfo.setText(mtTr("Legacy: world selected by content, address and port."));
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
                    worldInfo.setText(mtTr("World: %1 | Bound OpenMW content profile: %2").arg(p.label,p.contentProfile));
                }
                catch(const std::exception& e) { worldInfo.setText(QString::fromUtf8(e.what())); }
            }
            prefs.setValue("serverProfile",id);
            prefs.sync();
        };
        auto refreshWorlds=[&](const QString& id) {
            worlds.blockSignals(true);
            worlds.clear();
            worlds.addItem(mtTr("Legacy / automatic world"),QString());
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
            const auto label=QInputDialog::getText(&dialog,mtTr("Create independent world"),
                mtTr("Profile name"),QLineEdit::Normal,{},&ok).trimmed();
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
                status.setText(mtTr("Independent world created. Start Server to initialize its save."));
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
                label=QInputDialog::getText(&dialog,mtTr("Save server profile"),
                    mtTr("Profile name"),QLineEdit::Normal,label,&ok).trimmed();
                if (!ok) return false;
            }
            writeServerProfile(root,captureSettings(id,label,old.contentId,old.contentProfile));
            if (rename) refreshWorlds(id);
            return true;
        };
        QObject::connect(&saveWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try { if (saveSettingsForWorld(true)) status.setText(mtTr("Profile settings saved.")); }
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
        auto refreshSaveList=[&] {
            backupList.clear();
            selectedSaveWorld.setText(mtTr("Selected world: %1").arg(worlds.currentText()));
            if (controller.active()) { backupList.addItem(mtTr("Stop the server before creating or restoring a backup.")); return; }
            try
            {
                const auto p=selectedWorld();
                for (const auto& id:snapshotIds(p.directory))
                {
                    const auto stamp=QFileInfo(p.directory+"/backups/"+id+"/snapshot.mtw").lastModified().toLocalTime().toString(Qt::ISODate);
                    auto* item=new QListWidgetItem(stamp+"  |  "+id.left(8),&backupList);
                    item->setData(Qt::UserRole,id);
                }
                if (!backupList.count()) backupList.addItem(mtTr("No snapshot files found."));
            }
            catch(const std::exception& e) { backupList.addItem(QString::fromUtf8(e.what())); }
        };
        QObject::connect(&refreshBackups,&QPushButton::clicked,&dialog,refreshSaveList);
        QObject::connect(&tabs,&QTabWidget::currentChanged,&dialog,[&](int index) {
            if (index==3) refreshSaveList();
        });
        QObject::connect(&backupWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try
            {
                const auto p=selectedWorld();
                const auto id=newWorldId();
                runSnapshotOperation(&dialog,root,{"--mt-world-backup",p.directory+"/world.mtw",p.identity,id});
                status.setText(mtTr("Verified backup created: %1").arg(id));
                refreshSaveList();
            }
            catch(const std::exception& e) { QMessageBox::warning(&dialog,mtTr("Backup failed"),QString::fromUtf8(e.what())); }
        });
        QObject::connect(&restoreWorld,&QPushButton::clicked,&dialog,[&] {
            if (controller.active()) return;
            try
            {
                const auto p=selectedWorld();
                const auto ids=snapshotIds(p.directory);
                if (ids.isEmpty()) { status.setText(mtTr("No backups for this world.")); return; }
                QStringList labels;
                for (const auto& id:ids) labels << QFileInfo(p.directory+"/backups/"+id+"/snapshot.mtw").lastModified()
                    .toLocalTime().toString(Qt::ISODate)+" | "+id;
                bool ok=false;
                const auto item=QInputDialog::getItem(&dialog,mtTr("Restore this world"),
                    mtTr("Select a backup"),labels,qMax(0,static_cast<int>(ids.indexOf(backupList.currentItem()?backupList.currentItem()->data(Qt::UserRole).toString():QString()))),false,&ok);
                if (!ok || !labels.contains(item)) return;
                if (QMessageBox::question(&dialog,mtTr("Confirm restore"),
                    mtTr("Replace the selected world's current state with this backup? Existing generations will be archived first."))
                    !=QMessageBox::Yes) return;
                const auto safety=newWorldId();
                runSnapshotOperation(&dialog,root,{"--mt-world-restore",p.directory+"/world.mtw",p.identity,
                    ids[labels.indexOf(item)],safety});
                status.setText(mtTr("World restored. Pre-restore archive: %1").arg(safety));
                refreshSaveList();
            }
            catch(const std::exception& e) { QMessageBox::warning(&dialog,mtTr("Restore failed"),QString::fromUtf8(e.what())); }
        });
        auto validate = [&] {
            if (!mwmp::validServerAddress(address.text().toStdString()) || !validName(name.text()))
            {
                status.setText(mtTr("Enter a numeric IPv4 address and a valid ASCII player name (1-32 bytes)."));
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
            { status.setText(mtTr("Invalid private registry IPv4.")); return false; }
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
            { status.setText(mtTr("Enter your adapter IPv4 and a valid ASCII server name (1-100 bytes).")); return; }
            if (discovery.isChecked() && hostPort.value() == 65535) { status.setText(mtTr("Discovery needs a game port below 65535.")); return; }
            if (QMessageBox::question(&dialog, mtTr("Start private server"),
                mtTr("Start one server for this content profile? Use only your own adapter address and a trusted private network. Do not start a second server on the same save.")) != QMessageBox::Yes) return;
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
                status.setText(mtTr("Starting managed server. Join My Server becomes available after native readiness."));
            }
            catch (const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        auto joinGame = [&] {
            if (!validate()) return;
            if (controller.active() && address.text() == controller.address() && port.value() == controller.port() && !controller.isReady())
            { status.setText(mtTr("Your server is not ready yet.")); return; }
            try
            {
                QByteArray script;
                const auto manifest=contentManifest(paths,script);
                const auto local=parseManifest(manifest);
                const auto remote=fetchServerMods(&dialog,address.text(),port.value());
                if (remote.cancelled) return;
                if (remote.complete && (!remote.buildMatches || (remote.enforced && !modsMatch(local,remote.entries))))
                {
                    status.setText(mtTr("Server build or ordered mod requirements do not match. Open Mod Manager for details."));
                    showModManager(&dialog,manifest,address.text(),port.value(),profileName,true);
                    return;
                }
                if (!remote.complete || !remote.enforced)
                {
                    if (QMessageBox::question(&dialog,mtTr("Content compatibility unverified"),
                        mtTr("A complete enforced mod check is unavailable. Continue using the game's own connection checks?"))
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
            else status.setText(mtTr("Cannot start game client."));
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
            backupWorld.setEnabled(!active); restoreWorld.setEnabled(!active); refreshBackups.setEnabled(!active);
            saveWorld.setEnabled(!active && !worlds.currentData().toString().isEmpty());
            editMods.setEnabled(!active);
            registry.setEnabled(!active); registryPort.setEnabled(!active);
            stop.setEnabled(active && !controller.isStopping());
            restart.setEnabled(controller.isReady());
            own.setEnabled(controller.isReady());
            serverState.setText(mtTr("Server: %1 | Players: %2 | Endpoint: %3:%4")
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
        if (controller.active()) tabs.setCurrentIndex(1);
        QObject::connect(&close, &QPushButton::clicked, &dialog, &QDialog::reject);
        if (smokeTest)
        {
            if (tabs.count()!=6 || tabs.tabText(0)!=mtTr("Join") || tabs.tabText(3)!=mtTr("Saves")
                || localFiles.rowCount()!=fileOrder || dialog.styleSheet().isEmpty())
                throw std::runtime_error("Multiplayer tab layout self-test failed");
            QTimer::singleShot(0,&dialog,[&] {
                for (int i=0;i<tabs.count();++i) if (i!=3) tabs.setCurrentIndex(i);
                dialog.reject();
            });
        }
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
            const auto previousLanguage=activeLanguage();
            activeLanguage()="ru";
            if (mtTr("Join")==QStringLiteral("Join") || mtTr("Saves")==QStringLiteral("Saves")) return 17;
            showDialog(nullptr,{fixture},true,"Fixture","ru");
            activeLanguage()="en";
            if (mtTr("Join")!=QStringLiteral("Join")) return 18;
            showDialog(nullptr,{fixture},true,"Fixture","en");
            activeLanguage()=previousLanguage;
            return 0;
        }
        catch (...) { return 6; }
    }
}
