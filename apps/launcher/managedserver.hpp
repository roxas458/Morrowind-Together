#pragma once
#include <QCoreApplication>
#include "mtappearance.hpp"
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QRegularExpression>
#include <QElapsedTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace Launcher::Multiplayer
{
    // One controller for the launcher lifetime, not the modal multiplayer window.
    class ManagedProcess : public QObject
    {
        QProcess process;
        QByteArray partial;
        QStringList lines;
        QString stateText = mtTr("Stopped");
        QString playerCount = "-";
        QString hostAddress;
        int hostPort = 0;
        bool ready = false, stopping = false, restart = false, saveOk = false;
        QElapsedTimer transition;

        void append(const QString& line)
        {
            lines.append(line.left(2048));
            while (lines.size() > 300) lines.removeFirst();
        }
        void readOutput()
        {
            partial += process.readAllStandardOutput();
            qsizetype pos;
            while ((pos = partial.indexOf('\n')) >= 0)
            {
                const auto line = QString::fromUtf8(partial.left(pos)).trimmed();
                partial.remove(0, pos + 1);
                append(line);
                if (line == "MT_MANAGED_READY" && !stopping)
                {
                    ready = true;
                    stateText = mtTr("Running");
                }
                else if (line.startsWith("MT_MANAGED_PLAYERS "))
                    playerCount = line.mid(19);
                else if (line == "MT_MANAGED_SAVE_OK")
                    saveOk = true;
                else if (line == "MT_MANAGED_SAVE_FAILED")
                    stateText = mtTr("World save failed");
            }
            if (partial.size() > 8192) { append(QString::fromUtf8(partial.left(2048))); partial.clear(); }
        }
        void sendStop()
        {
            if (process.state() == QProcess::Running)
            {
                process.write("STOP\n");
                process.closeWriteChannel();
            }
        }
        void launch()
        {
            ready = stopping = saveOk = false;
            partial.clear();
            playerCount = "-";
            stateText = mtTr("Starting");
            transition.restart();
            append(mtTr("--- Starting dedicated server ---"));
            process.start();
        }
    public:
        explicit ManagedProcess(QObject* parent) : QObject(parent)
        {
            process.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
            process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
                args->flags &= ~CREATE_NEW_CONSOLE;
                args->flags |= CREATE_NO_WINDOW;
            });
#endif
            connect(&process, &QProcess::readyReadStandardOutput, this, [this] { readOutput(); });
            connect(&process, &QProcess::started, this, [this] { if (stopping) sendStop(); });
            connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
                append(process.errorString());
                if (error == QProcess::FailedToStart)
                {
                    ready = stopping = restart = false;
                    stateText = mtTr("Failed to start");
                }
            });
            connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) {
                    readOutput();
                    if (!partial.isEmpty()) { append(QString::fromUtf8(partial)); partial.clear(); }
                    const bool clean = code == 0 && status == QProcess::NormalExit && saveOk;
                    const bool again = restart && clean;
                    ready = stopping = restart = false;
                    playerCount = "-";
                    stateText = clean ? mtTr("Stopped — world saved") : mtTr("Exited — clean save not confirmed");
                    append(mtTr("Server exited with code %1").arg(code));
                    if (again) launch();
                });
        }
        bool active() const { return process.state() != QProcess::NotRunning; }
        bool isReady() const { return active() && ready && !stopping; }
        bool isStopping() const { return stopping; }
        QString address() const { return hostAddress; }
        int port() const { return hostPort; }
        QString players() const { return playerCount; }
        QString log() const { return lines.join('\n'); }
        QString status() const
        {
            if (active() && transition.isValid() && transition.elapsed() > 15000)
            {
                if (stopping) return mtTr("Waiting for save and shutdown; process not forcibly terminated");
                if (!ready) return mtTr("Still starting — check logs");
            }
            return stateText;
        }
        bool start(const QString& program, const QString& directory, const QStringList& arguments,
            const QString& address, int port)
        {
            if (active()) return false;
            process.setProgram(program);
            process.setWorkingDirectory(directory);
            process.setArguments(arguments);
            hostAddress = address;
            hostPort = port;
            restart = false;
            launch();
            return true;
        }
        void stop(bool again = false)
        {
            if (!active()) return;
            if (stopping) { if (!again) restart = false; return; }
            restart = again;
            stopping = true;
            ready = false;
            stateText = again ? mtTr("Saving before restart") : mtTr("Saving before shutdown");
            transition.restart();
            sendStop();
        }
    };

    inline ManagedProcess& managedServer()
    {
        static auto* controller = new ManagedProcess(QCoreApplication::instance());
        return *controller;
    }
}
