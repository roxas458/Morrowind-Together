#pragma once
#include <QDir>
#include "mtappearance.hpp"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <QRegularExpression>
#include <QDateTime>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <QProcess>
#include <QEventLoop>
#include <QComboBox>
#include <QCryptographicHash>
#include <stdexcept>
#include <components/openmw-mp/ServerAddress.hpp>

namespace Launcher::Multiplayer
{
    inline QString newWorldId()
    {
        auto id=QUuid::createUuid().toString(QUuid::WithoutBraces);
        return id.remove('-');
    }
    inline bool validProfileId(const QString& id)
    {
        static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{32}$"));
        return pattern.match(id).hasMatch();
    }
    inline QString namedProfileDirectory(const QDir& root,const QString& id)
    {
        if (!validProfileId(id)) throw std::runtime_error("Invalid server profile identifier");
        const auto path=root.absoluteFilePath("mt-world-"+id);
        if (QFileInfo(path).isSymLink()) throw std::runtime_error("Symbolic profile directory not supported");
        return path;
    }
    struct ServerProfileSettings
    {
        QString id, label, contentProfile, contentId, hostname, address, registry;
        int port=25565, capacity=4, registryPort=25561;
        bool discovery=true;
    };
    inline bool validProfileSettings(const ServerProfileSettings& p)
    {
        if (!validProfileId(p.id) || p.label.trimmed().isEmpty() || p.label.size()>100
            || p.contentProfile.size()>256 || p.contentId.size()!=67 || !p.contentId.startsWith("mt-")
            || p.hostname.trimmed().isEmpty() || p.hostname.size()>100
            || !mwmp::validServerAddress(p.address.toStdString())
            || (!p.registry.isEmpty() && !mwmp::validServerAddress(p.registry.toStdString()))
            || p.port<1 || p.port>65535 || p.capacity<1 || p.capacity>64
            || p.registryPort<1 || p.registryPort>65535 || (p.discovery && p.port==65535)) return false;
        static const QRegularExpression digest(QStringLiteral("^mt-[0-9a-f]{64}$"));
        if (!digest.match(p.contentId).hasMatch()) return false;
        for (auto c:p.hostname) if (c.unicode()<32 || c.unicode()>126) return false;
        for (auto c:p.label) if (c.unicode()<32) return false;
        return true;
    }
    inline ServerProfileSettings readServerProfile(const QDir& root,const QString& id)
    {
        QFile file(namedProfileDirectory(root,id)+"/server-profile.json");
        if (!file.open(QIODevice::ReadOnly) || file.size()>16384)
            throw std::runtime_error("Cannot read server profile metadata");
        QJsonParseError error{};
        const auto doc=QJsonDocument::fromJson(file.read(16385),&error);
        if (error.error!=QJsonParseError::NoError || !doc.isObject())
            throw std::runtime_error("Invalid server profile metadata");
        const auto o=doc.object();
        ServerProfileSettings p;
        p.id=id; p.label=o.value("label").toString(); p.contentProfile=o.value("contentProfile").toString();
        p.contentId=o.value("contentId").toString(); p.hostname=o.value("hostname").toString();
        p.address=o.value("address").toString(); p.registry=o.value("registry").toString();
        p.port=o.value("port").toInt(-1); p.capacity=o.value("capacity").toInt(-1);
        p.registryPort=o.value("registryPort").toInt(-1); p.discovery=o.value("discovery").toBool(false);
        if (o.value("schema").toInt()!=1 || o.value("id").toString()!=id || !o.value("discovery").isBool()
            || !validProfileSettings(p)) throw std::runtime_error("Invalid server profile fields");
        return p;
    }
    inline void writeServerProfile(const QDir& root,const ServerProfileSettings& p)
    {
        if (!validProfileSettings(p)) throw std::runtime_error("Invalid server profile settings");
        const auto path=namedProfileDirectory(root,p.id)+"/server-profile.json";
        if (QFileInfo::exists(path))
        {
            const auto prior=readServerProfile(root,p.id);
            if (prior.contentId!=p.contentId) throw std::runtime_error("Cannot change a world's content identity");
        }
        const QJsonObject object{{"schema",1},{"id",p.id},{"label",p.label},{"contentProfile",p.contentProfile},
            {"contentId",p.contentId},{"hostname",p.hostname},{"address",p.address},{"port",p.port},
            {"capacity",p.capacity},{"registry",p.registry},{"registryPort",p.registryPort},{"discovery",p.discovery}};
        QSaveFile file(path);
        const auto data=QJsonDocument(object).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(data)!=data.size() || !file.commit())
            throw std::runtime_error("Cannot save server profile metadata");
    }
    inline QList<ServerProfileSettings> listServerProfiles(const QDir& root)
    {
        QList<ServerProfileSettings> list;
        for (const auto& dir:root.entryList({"mt-world-*"},QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Name))
        {
            const auto id=dir.mid(9);
            try { list.append(readServerProfile(root,id)); }
            catch(const std::exception&) {} // incomplete/corrupt directories are never overwritten
        }
        return list;
    }
    inline QString namedWorldIdentity(const QString& id,const QString& contentId)
    {
        if (!validProfileId(id)) throw std::runtime_error("Invalid server profile ID");
        return "mtw-"+id+"-"+contentId.mid(3);
    }
    inline QStringList snapshotIds(const QString& directory)
    {
        QStringList result;
        QDir root(directory+"/backups");
        if (QFileInfo(root.absolutePath()).isSymLink()) return result;
        for (const auto& dir:root.entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Time))
            if (validProfileId(dir) && QFileInfo(root.absoluteFilePath(dir+"/snapshot.mtw")).isFile()
                && !QFileInfo(root.absoluteFilePath(dir+"/snapshot.mtw")).isSymLink()) result << dir;
        return result;
    }
    inline QString runSnapshotOperation(QWidget* parent,const QDir& root,const QStringList& arguments)
    {
        QProcess process;
        process.setProgram(root.absoluteFilePath("tes3mp-server.exe"));
        process.setWorkingDirectory(root.absolutePath());
        process.setArguments(arguments);
        process.setProcessChannelMode(QProcess::MergedChannels);
        QProgressDialog progress(mtTr("Verifying world storage and completing disk operation..."),QString(),0,0,parent);
        progress.setWindowTitle(mtTr("World save management"));
        progress.setWindowModality(Qt::ApplicationModal);
        progress.setCancelButton(nullptr);
        progress.setWindowFlag(Qt::WindowCloseButtonHint,false);
        progress.setMinimumDuration(0);
        QEventLoop loop;
        QObject::connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),&loop,&QEventLoop::quit);
        QObject::connect(&process,&QProcess::errorOccurred,&loop,[&](QProcess::ProcessError error) {
            if (error==QProcess::FailedToStart) loop.quit();
        });
        progress.show();
        process.start();
        if (process.state()!=QProcess::NotRunning) loop.exec();
        progress.hide();
        const auto output=QString::fromUtf8(process.readAll()).trimmed();
        if (process.error()==QProcess::FailedToStart || process.exitStatus()!=QProcess::NormalExit
            || process.exitCode()!=0 || !output.contains("MT_WORLD_SNAPSHOT_OK"))
            throw std::runtime_error((output.isEmpty()?process.errorString():output).toStdString());
        return output;
    }
}
