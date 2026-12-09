#pragma once
#include <QDialog>
#include "mtappearance.hpp"
#include <QCheckBox>
#include <QGuiApplication>
#include <QClipboard>
#include <QColor>
#include <QBrush>
#include <functional>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QUdpSocket>
#include <QNetworkInterface>
#include <QTimer>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QMap>
#include <QSet>
#include <components/version/version.hpp>
#include <components/openmw-mp/Version.hpp>
#include <components/openmw-mp/ServerAddress.hpp>

namespace Launcher::Multiplayer
{
    inline bool browseServers(QWidget* parent, QLineEdit& address, QSpinBox& port,
        const QString& registryAddress, int registryPort, const QString& contentIdentity, bool test = false,
        const std::function<void(QWidget*,const QString&,int)>& inspectMods = {})
    {
        QDialog window(parent);
        window.setWindowTitle(mtTr("Morrowind Together - Server Browser (private test)"));
        applyMorrowindStyle(window);
        window.resize(1040, 540);
        QVBoxLayout layout(&window);
        QLabel status(mtTr("Refresh searches the selected endpoint, local network and optional private registry."));
        status.setWordWrap(true);
        layout.addWidget(&status);
        QLineEdit search;
        search.setPlaceholderText(mtTr("Filter by server name or address"));
        QHBoxLayout filters;
        filters.addWidget(&search,1);
        QCheckBox compatibleOnly(mtTr("Only compatible")), hideFull(mtTr("Hide full servers"));
        filters.addWidget(&compatibleOnly); filters.addWidget(&hideFull);
        layout.addLayout(&filters);
        QTableWidget table(0, 7);
        table.setHorizontalHeaderLabels({mtTr("Server"), mtTr("Address"), mtTr("Players"),
            mtTr("Ping (ms)"), mtTr("Version"), mtTr("Protocol"), mtTr("Compatibility")});
        table.setAlternatingRowColors(true);
        table.setSelectionBehavior(QAbstractItemView::SelectRows);
        table.setSelectionMode(QAbstractItemView::SingleSelection);
        table.setEditTriggers(QAbstractItemView::NoEditTriggers);
        table.horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table.horizontalHeader()->setStretchLastSection(true);
        layout.addWidget(&table);
        QHBoxLayout actions;
        QPushButton refresh(mtTr("Refresh")), select(mtTr("Select server")), close(mtTr("Close"));
        QPushButton inspect(mtTr("Inspect server mods"));
        inspect.setEnabled(false);
        select.setEnabled(false);
        QPushButton copy(mtTr("Copy address"));
        select.setObjectName("mtPrimary");
        copy.setEnabled(false);
        actions.addWidget(&refresh); actions.addWidget(&inspect); actions.addWidget(&copy);
        actions.addStretch(); actions.addWidget(&select); actions.addWidget(&close);
        layout.addLayout(&actions);
        QUdpSocket socket;
        QTimer timeout;
        timeout.setSingleShot(true);
        QElapsedTimer clock;
        QByteArray nonce;
        QMap<QString, qint64> sent;
        QSet<QString> discovered;
        bool masterAnswered = false;
        const QHostAddress registry(registryAddress);
        const bool hasRegistry = mwmp::validServerAddress(registryAddress.toStdString());
        QString localBuild = QString::fromStdString(std::string(Version::getCommitHash())).trimmed();
        auto key = [](const QHostAddress& ip, int p) { return ip.toString() + ":" + QString::number(p); };
        auto probe = [&](const QHostAddress& ip, int p) {
            if (p < 1 || p >= 65535 || ip.isNull()) return;
            const auto endpoint = key(ip, p);
            if (sent.contains(endpoint) || sent.size() >= 128) return;
            sent.insert(endpoint, clock.elapsed());
            socket.writeDatagram("MTB1\tPING\t" + nonce, ip, static_cast<quint16>(p + 1));
        };
        auto filter = [&] {
            for (int i = 0; i < table.rowCount(); ++i)
            {
                if (!table.item(i,0) || !table.item(i,1)) continue;
                const bool textMatch=table.item(i,0)->text().contains(search.text(),Qt::CaseInsensitive)
                    || table.item(i,1)->text().contains(search.text(),Qt::CaseInsensitive);
                const bool canJoin=table.item(i,0)->data(Qt::UserRole).toBool();
                const bool full=table.item(i,0)->data(Qt::UserRole+1).toBool();
                table.setRowHidden(i,!textMatch || (compatibleOnly.isChecked()&&!canJoin) || (hideFull.isChecked()&&full));
            }
        };
        auto selection = [&] {
            const int row = table.currentRow();
            select.setEnabled(row >= 0 && !table.isRowHidden(row)
                && table.item(row, 0) && table.item(row, 0)->data(Qt::UserRole).toBool());
            const bool available=row>=0 && !table.isRowHidden(row) && table.item(row,1);
            inspect.setEnabled(static_cast<bool>(inspectMods) && available);
            copy.setEnabled(available);
        };
        QObject::connect(&search, &QLineEdit::textChanged, &window, [&]{ filter(); selection(); });
        QObject::connect(&compatibleOnly,&QCheckBox::toggled,&window,[&]{ filter(); selection(); });
        QObject::connect(&hideFull,&QCheckBox::toggled,&window,[&]{ filter(); selection(); });
        QObject::connect(&copy,&QPushButton::clicked,&window,[&] {
            const int row=table.currentRow();
            if (copy.isEnabled() && row>=0 && table.item(row,1))
                QGuiApplication::clipboard()->setText(table.item(row,1)->text());
        });
        QObject::connect(&table, &QTableWidget::itemSelectionChanged, &window, selection);
        auto choose = [&] {
            const int row = table.currentRow();
            if (row < 0 || !select.isEnabled()) return;
            address.setText(table.item(row, 1)->data(Qt::UserRole).toString());
            port.setValue(table.item(row, 1)->data(Qt::UserRole + 1).toInt());
            window.accept();
        };
        QObject::connect(&inspect,&QPushButton::clicked,&window,[&] {
            const int row=table.currentRow();
            if (inspectMods && inspect.isEnabled() && row>=0 && table.item(row,1))
                inspectMods(&window,table.item(row,1)->data(Qt::UserRole).toString(),table.item(row,1)->data(Qt::UserRole+1).toInt());
        });
        QObject::connect(&select, &QPushButton::clicked, &window, choose);
        QObject::connect(&table, &QTableWidget::cellDoubleClicked, &window, [&](int, int){ choose(); });
        QObject::connect(&close, &QPushButton::clicked, &window, &QDialog::reject);
        QObject::connect(&socket, &QUdpSocket::readyRead, &window, [&] {
            while (socket.hasPendingDatagrams())
            {
                QHostAddress from; quint16 sourcePort = 0;
                QByteArray bytes(2048, '\0');
                const auto size = socket.readDatagram(bytes.data(), bytes.size(), &from, &sourcePort);
                if (size < 0 || size >= bytes.size() || !timeout.isActive()) continue;
                bytes.resize(static_cast<int>(size));
                const auto f = bytes.split('\t');
                if (f.size() < 3 || f[0] != "MTB1" || f[2] != nonce) continue;
                if (f[1] == "LIST" && hasRegistry && from == registry && sourcePort == registryPort)
                {
                    masterAnswered = true;
                    for (int i = 3; i < f.size() && i < 51; ++i)
                    {
                        const auto ep = f[i].split(':');
                        bool ok = false;
                        if (ep.size() != 2 || !mwmp::validServerAddress(ep[0].toStdString())) continue;
                        const int p = ep[1].toInt(&ok);
                        if (ok) probe(QHostAddress(QString::fromLatin1(ep[0])), p);
                    }
                    continue;
                }
                if (f[1] != "PONG" || f.size() != 12 || !mwmp::validServerAddress(from.toString().toStdString())) continue;
                bool a=false,b=false,c=false,d=false;
                const int p=f[3].toInt(&a), players=f[4].toInt(&b), max=f[5].toInt(&c), protocol=f[6].toInt(&d);
                if (!a || !b || !c || !d || p < 1 || p >= 65535 || sourcePort != p+1
                    || players < 0 || max < 1 || max > 65535 || players > max || f[11].size() > 100) continue;
                const auto endpoint = key(from,p);
                if (discovered.contains(endpoint) || discovered.size() >= 64) continue;
                qint64 start = sent.value(endpoint, -1);
                // Broadcast replies use the measured time of the broadcast query.
                if (start < 0 && p == port.value())
                    for (auto it = sent.cbegin(); it != sent.cend(); ++it)
                        if (it.key().endsWith(":" + QString::number(p))) { start = it.value(); break; }
                if (start < 0) continue;
                discovered.insert(endpoint);
                const bool buildOk = protocol == TES3MP_PROTO_VERSION && QString::fromLatin1(f[8]) == localBuild;
                const bool contentOk = !contentIdentity.isEmpty() && QString::fromLatin1(f[9]) == contentIdentity;
                const bool joinable = buildOk && contentOk && f[10] == "0";
                const int row = table.rowCount(); table.insertRow(row);
                const QStringList values{QString::fromLatin1(f[11]), endpoint, QString::number(players)+"/"+QString::number(max),
                    QString::number(clock.elapsed()-start), QString::fromLatin1(f[7]), QString::number(protocol),
                    !buildOk ? mtTr("Different build") : !contentOk ? mtTr("Content mismatch / unknown")
                    : f[10] != "0" ? mtTr("Password unsupported") : mtTr("Compatible")};
                for (int i=0;i<values.size();++i) table.setItem(row,i,new QTableWidgetItem(values[i]));
                table.item(row,0)->setData(Qt::UserRole,joinable);
                table.item(row,0)->setData(Qt::UserRole+1,players>=max);
                table.item(row,6)->setForeground(QBrush(QColor(joinable?"#b9cf9a":"#efbd87")));
                table.item(row,1)->setData(Qt::UserRole,from.toString());
                table.item(row,1)->setData(Qt::UserRole+1,p);
                filter(); selection();
            }
        });
        QObject::connect(&timeout, &QTimer::timeout, &window, [&] {
            if (test)
            {
                if (masterAnswered)
                    for (int i = 0; i < table.rowCount(); ++i)
                        if (table.item(i,0)->data(Qt::UserRole).toBool())
                        {
                            table.selectRow(i); selection(); choose(); return;
                        }
                window.reject(); return;
            }
            refresh.setEnabled(true);
            status.setText(mtTr("%1 responding server(s). %2").arg(table.rowCount()).arg(
                hasRegistry && !masterAnswered ? mtTr("Private registry did not respond; direct connect remains available.")
                : mtTr("Only directly responding endpoints are shown.")));
        });
        auto run = [&] {
            if (socket.state() == QAbstractSocket::UnconnectedState && !socket.bind(QHostAddress(QHostAddress::AnyIPv4), 0))
            { status.setText(socket.errorString()); if (test) window.reject(); return; }
            table.setRowCount(0); select.setEnabled(false); inspect.setEnabled(false); copy.setEnabled(false); sent.clear(); discovered.clear(); masterAnswered=false;
            nonce = QByteArray::number(QRandomGenerator::global()->generate64(),16).rightJustified(16,'0');
            clock.restart(); timeout.start(2500); refresh.setEnabled(false);
            status.setText(mtTr("Searching for private servers..."));
            probe(QHostAddress(address.text()), port.value());
            probe(QHostAddress(QHostAddress::LocalHost), port.value());
            for (const auto& iface : QNetworkInterface::allInterfaces())
                if (iface.flags().testFlag(QNetworkInterface::IsUp))
                    for (const auto& entry : iface.addressEntries())
                        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !entry.broadcast().isNull())
                            probe(entry.broadcast(), port.value());
            if (hasRegistry) socket.writeDatagram("MTB1\tLIST\t"+nonce,registry,static_cast<quint16>(registryPort));
        };
        QObject::connect(&refresh, &QPushButton::clicked, &window, run);
        QTimer::singleShot(0,&window,run);
        return window.exec() == QDialog::Accepted;
    }
}
