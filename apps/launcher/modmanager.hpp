#pragma once
#include <QDialog>
#include "mtappearance.hpp"
#include <QColor>
#include <QBrush>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTableWidget>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QUdpSocket>
#include <QRandomGenerator>
#include <QElapsedTimer>
#include <QTimer>
#include <QMessageBox>
#include <cmath>
#include <QStringList>
#include <string>
#include <stdexcept>
#include <components/openmw-mp/ServerAddress.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/version/version.hpp>

namespace Launcher::Multiplayer
{
    struct ModEntry { QString name; QList<quint32> hashes; };
    using ModList = QList<ModEntry>;
    inline bool validModName(const QString& name)
    {
        if (name.isEmpty() || name.size() > 256 || name == "." || name == "..") return false;
        for (auto c : name)
            if (c.unicode() < 32 || c.unicode() > 126 || c == '/' || c == '\\' || c == '"') return false;
        return true;
    }
    inline ModList parseManifest(const QByteArray& bytes)
    {
        QJsonParseError error{};
        const auto doc = QJsonDocument::fromJson(bytes,&error);
        if (bytes.size() > 512*1024 || error.error != QJsonParseError::NoError || !doc.isArray()
            || doc.array().isEmpty() || doc.array().size() > 1000)
            throw std::runtime_error("Invalid content manifest");
        ModList result;
        QSet<QString> seen;
        for (const auto& value : doc.array())
        {
            const auto row = value.toArray();
            if (row.size() != 2 || !row[0].isString() || !row[1].isDouble())
                throw std::runtime_error("Invalid content manifest entry");
            const auto name = row[0].toString();
            const auto hash = row[1].toDouble();
            if (!validModName(name) || seen.contains(name.toCaseFolded())
                || hash < 0 || hash > 4294967295.0 || std::floor(hash) != hash)
                throw std::runtime_error("Invalid or duplicate content manifest entry");
            seen.insert(name.toCaseFolded());
            result.append(ModEntry{name,{static_cast<quint32>(hash)}});
        }
        return result;
    }
    struct ModDifference { QString name; int localIndex, remoteIndex; QString status; bool matches; };
    inline QList<ModDifference> compareMods(const ModList& local, const ModList& remote)
    {
        QMap<QString,int> localIndex, remoteIndex;
        for (int i=0;i<local.size();++i) localIndex.insert(local[i].name.toCaseFolded(),i);
        for (int i=0;i<remote.size();++i) remoteIndex.insert(remote[i].name.toCaseFolded(),i);
        QList<ModDifference> result;
        for (int i=0;i<remote.size();++i)
        {
            const auto& wanted=remote[i];
            const int j=localIndex.value(wanted.name.toCaseFolded(),-1);
            QStringList reasons;
            if (j<0) reasons << mtTr("Missing / not enabled");
            else
            {
                if (j!=i) reasons << mtTr("Wrong load order");
                if (!wanted.hashes.isEmpty() && !wanted.hashes.contains(local[j].hashes.value(0)))
                    reasons << mtTr("CRC32 mismatch");
            }
            result.append(ModDifference{wanted.name,j,i,reasons.isEmpty()
                ? (wanted.hashes.isEmpty() ? mtTr("Checksum not required") : mtTr("Match"))
                : reasons.join("; "),reasons.isEmpty()});
        }
        for (int i=0;i<local.size();++i)
            if (!remoteIndex.contains(local[i].name.toCaseFolded()))
                result.append(ModDifference{local[i].name,i,-1,mtTr("Extra enabled file"),false});
        return result;
    }
    inline bool modsMatch(const ModList& local,const ModList& remote)
    {
        if (local.isEmpty() || remote.isEmpty()) return false;
        for (const auto& diff : compareMods(local,remote)) if (!diff.matches) return false;
        return true;
    }
    inline QString hashesText(const QList<quint32>& hashes)
    {
        QStringList result;
        for (auto hash : hashes) result << QString::number(hash,16).rightJustified(8,'0').toUpper();
        return result.isEmpty() ? mtTr("Any") : result.join(", ");
    }
    struct RemoteMods
    {
        ModList entries;
        bool complete=false, buildMatches=false, enforced=false, cancelled=false;
        QString error;
    };

    // A modal progress window keeps Qt responsive. No remote paths are accessed;
    // only bounded metadata replies from the selected numeric endpoint are accepted.
    inline RemoteMods fetchServerMods(QWidget* parent,const QString& address,int port)
    {
        RemoteMods result;
        if (!mwmp::validServerAddress(address.toStdString()) || port<1 || port>=65535)
        { result.error=mtTr("No discovery endpoint for this address or port."); return result; }
        QDialog dialog(parent);
        applyMorrowindStyle(dialog);
        dialog.setWindowTitle(mtTr("Checking server mods"));
        QVBoxLayout layout(&dialog);
        QLabel label(mtTr("Requesting server content requirements..."));
        QPushButton cancel(mtTr("Cancel"));
        layout.addWidget(&label); layout.addWidget(&cancel);
        QObject::connect(&cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
        QUdpSocket socket;
        if (!socket.bind(QHostAddress(QHostAddress::AnyIPv4),0))
        { result.error=socket.errorString(); return result; }
        const QHostAddress endpoint(address);
        const auto nonce=QByteArray::number(QRandomGenerator::global()->generate64(),16).rightJustified(16,'0');
        const auto localBuild=QByteArray::fromStdString(std::string(Version::getCommitHash())).trimmed();
        QMap<int,ModEntry> rows;
        QMap<int,qint64> sent;
        int total=-1;
        QByteArray build, protocol, enforcement;
        QElapsedTimer clock;
        QTimer timer;
        auto send=[&](int index) {
            socket.writeDatagram("MTB1\tMODS\t"+nonce+"\t"+QByteArray::number(index),endpoint,static_cast<quint16>(port+1));
            sent[index]=clock.elapsed();
        };
        auto fail=[&](const QString& reason) { result.error=reason; dialog.reject(); };
        auto tick=[&] {
            const auto now=clock.elapsed();
            if ((total<0 && now>2500) || now>30000)
            { fail(mtTr("Server did not return a complete mod list. Discovery may be disabled or unreachable.")); return; }
            int count=0;
            for (int i=0;i<(total<0?1:total) && count<16;++i)
                if (!rows.contains(i) && (!sent.contains(i) || now-sent.value(i)>=500))
                { send(i); ++count; }
        };
        QObject::connect(&timer,&QTimer::timeout,&dialog,tick);
        QObject::connect(&socket,&QUdpSocket::readyRead,&dialog,[&] {
            for (int budget=0;budget<64 && socket.hasPendingDatagrams();++budget)
            {
                QHostAddress from; quint16 source=0;
                QByteArray data(1201,'\0');
                const auto n=socket.readDatagram(data.data(),data.size(),&from,&source);
                if (n<0 || n>1200 || from!=endpoint || source!=port+1) continue;
                data.resize(static_cast<int>(n));
                const auto f=data.split('\t');
                if (f.size()!=10 || f[0]!="MTB1" || f[1]!="MOD" || f[2]!=nonce) continue;
                bool countOk=false,indexOk=false;
                const int count=f[3].toInt(&countOk),index=f[4].toInt(&indexOk);
                if (!countOk || !indexOk || count<0 || count>1000 || index<0
                    || index>=(count==0?1:count) || !sent.contains(index)
                    || (f[7]!="0" && f[7]!="1") || f[6].size()>64) continue;
                if (total<0)
                { total=count; protocol=f[5]; build=f[6]; enforcement=f[7]; }
                if (total!=count || protocol!=f[5] || build!=f[6] || enforcement!=f[7])
                { fail(mtTr("Server requirements changed during retrieval.")); return; }
                if (total>0)
                {
                    const auto name=QString::fromLatin1(f[8]);
                    if (!validModName(name)) continue;
                    ModEntry entry{name,{}};
                    if (!f[9].isEmpty())
                    {
                        const auto parts=f[9].split(',');
                        if (parts.size()>50) continue;
                        bool valid=true;
                        for (const auto& part : parts)
                        {
                            bool ok=false; const auto hash=part.toUInt(&ok);
                            if (!ok) { valid=false; break; }
                            entry.hashes.append(hash);
                        }
                        if (!valid) continue;
                    }
                    if (rows.contains(index) && (rows[index].name!=entry.name || rows[index].hashes!=entry.hashes))
                    { fail(mtTr("Server changed a content requirement during retrieval.")); return; }
                    rows.insert(index,entry);
                }
                label.setText(mtTr("Received %1 / %2 requirements").arg(rows.size()).arg(total));
                if (rows.size()==total)
                {
                    QSet<QString> seen;
                    for (int i=0;i<total;++i)
                    {
                        auto entry=rows.value(i);
                        if (seen.contains(entry.name.toCaseFolded()))
                        { fail(mtTr("Server returned duplicate filenames.")); return; }
                        seen.insert(entry.name.toCaseFolded());
                        result.entries.append(entry);
                    }
                    result.complete=true;
                    result.buildMatches=protocol==QByteArray::number(TES3MP_PROTO_VERSION) && build==localBuild;
                    result.enforced=enforcement=="1";
                    dialog.accept(); return;
                }
            }
        });
        clock.start(); timer.start(50);
        QTimer::singleShot(0,&dialog,tick);
        dialog.exec();
        timer.stop();
        if (!result.complete && result.error.isEmpty()) { result.cancelled=true; result.error=mtTr("Check cancelled."); }
        return result;
    }

    inline void showModManager(QWidget* parent,const QByteArray& manifest,const QString& address,int port,
        const QString& profileName,bool fetchImmediately=false)
    {
        const auto local=parseManifest(manifest);
        QDialog dialog(parent);
        dialog.setWindowTitle(mtTr("Morrowind Together - Multiplayer Mod Manager"));
        applyMorrowindStyle(dialog);
        dialog.resize(990,540);
        QVBoxLayout layout(&dialog);
        QLabel info(mtTr("OpenMW profile: %1 | %2 enabled files. Edit and clone profiles in Data Files.").arg(profileName).arg(local.size()));
        info.setWordWrap(true); layout.addWidget(&info);
        QLabel status(mtTr("Local manifest. Compare with a live server or import a host manifest."));
        status.setWordWrap(true); layout.addWidget(&status);
        QTableWidget table(0,6);
        table.setHorizontalHeaderLabels({mtTr("Content file"),mtTr("Local order"),mtTr("Server order"),
            mtTr("Local CRC32"),mtTr("Server CRC32"),mtTr("Status")});
        table.setAlternatingRowColors(true);
        table.setEditTriggers(QAbstractItemView::NoEditTriggers);
        table.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table.horizontalHeader()->setStretchLastSection(true);
        layout.addWidget(&table);
        auto add=[&](const QStringList& values) {
            const int row=table.rowCount(); table.insertRow(row);
            for (int i=0;i<values.size();++i) table.setItem(row,i,new QTableWidgetItem(values[i]));
        };
        for (int i=0;i<local.size();++i)
            add({local[i].name,QString::number(i+1),"-",hashesText(local[i].hashes),"-",mtTr("Enabled")});
        auto display=[&](const ModList& remote,const QString& prefix) {
            table.setRowCount(0);
            for (const auto& d:compareMods(local,remote))
            {
                add({d.name,d.localIndex<0?"-":QString::number(d.localIndex+1),
                    d.remoteIndex<0?"-":QString::number(d.remoteIndex+1),
                    d.localIndex<0?"-":hashesText(local[d.localIndex].hashes),
                    d.remoteIndex<0?"-":hashesText(remote[d.remoteIndex].hashes),d.status});
                table.item(table.rowCount()-1,5)->setForeground(QBrush(QColor(d.matches?"#b9cf9a":"#efbd87")));
            }
            status.setText(prefix+" "+(modsMatch(local,remote)?mtTr("Ordered requirements match."):
                mtTr("Content mismatch. Correct the Data Files profile before joining.")));
        };
        QHBoxLayout controls;
        QPushButton check(mtTr("Check live server")),importFile(mtTr("Import host manifest")),
            exportFile(mtTr("Export local manifest")),close(mtTr("Close"));
        check.setObjectName("mtPrimary");
        controls.addWidget(&check);controls.addWidget(&importFile);controls.addWidget(&exportFile);controls.addWidget(&close);
        layout.addLayout(&controls);
        auto checkLive=[&] {
            const auto remote=fetchServerMods(&dialog,address,port);
            if (!remote.complete) { status.setText(remote.error); return; }
            display(remote.entries,remote.buildMatches?mtTr("Live server:"):
                mtTr("Live server uses a different build."));
            if (!remote.enforced) status.setText(status.text()+" "+mtTr("Server does not enforce content."));
        };
        QObject::connect(&check,&QPushButton::clicked,&dialog,checkLive);
        QObject::connect(&importFile,&QPushButton::clicked,&dialog,[&] {
            const auto path=QFileDialog::getOpenFileName(&dialog,mtTr("Open host manifest"),{},mtTr("JSON manifests (*.json)"));
            if (path.isEmpty()) return;
            QFile file(path);
            try
            {
                if (!file.open(QIODevice::ReadOnly) || file.size()>512*1024) throw std::runtime_error("Cannot read bounded manifest");
                display(parseManifest(file.read(512*1024+1)),mtTr("Imported manifest (not a live server check):"));
            }
            catch(const std::exception& e) { status.setText(QString::fromUtf8(e.what())); }
        });
        QObject::connect(&exportFile,&QPushButton::clicked,&dialog,[&] {
            const auto path=QFileDialog::getSaveFileName(&dialog,mtTr("Export enabled content"),"manifest.json",mtTr("JSON manifests (*.json)"));
            if (path.isEmpty()) return;
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(manifest+"\n")!=manifest.size()+1 || !file.commit())
                status.setText(mtTr("Manifest export failed."));
            else status.setText(mtTr("Exported names and CRC32 only; no game data copied."));
        });
        QObject::connect(&close,&QPushButton::clicked,&dialog,&QDialog::reject);
        if (fetchImmediately) QTimer::singleShot(0,&dialog,checkLive);
        dialog.exec();
    }
}
