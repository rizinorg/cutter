#ifndef DEBUGCONTROLLER_H
#define DEBUGCONTROLLER_H

#include "core/CutterCommon.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class RizinTask;
class RizinTaskDialog;
class Session;

/**
 * @brief Debugging, emulation and tracing of a Session's core
 *
 * Owned by its Session, @see Session::debug()
 */
class CUTTER_EXPORT DebugController : public QObject
{
    Q_OBJECT

public:
    explicit DebugController(Session *session);
    ~DebugController() override = default;

    void setCurrentDebugThread(int tid);
    /**
     * @brief Attach to a given pid from a debug session
     */
    void setCurrentDebugProcess(int pid);

    void startDebug();
    void startEmulation();
    /**
     * @brief attach to a remote debugger
     * @param uri remote debugger uri
     * @note attachedRemote(bool) signals the result
     */
    void attachRemote(const QString &uri);
    void attachDebug(int pid);
    void stopDebug();
    void suspendDebug();
    void syncAndSeekProgramCounter();
    void continueDebug();
    void continueBackDebug();
    void continueUntilCall();
    void continueUntilSyscall();
    void continueUntilDebug(ut64 offset);
    void stepDebug();
    void stepOverDebug();
    void stepOutDebug();
    void stepBackDebug();

    void startTraceSession();

    QString getActiveDebugPlugin();
    QStringList getDebugPlugins();
    void setDebugPlugin(const QString &plugin);
    bool isDebugTaskInProgress();

    void stopTraceSession();

    bool isCurrentlyDebugging() const;
    bool isCurrentlyEmulating() const;
    bool isCurrentlyRemoteDebugging() const;
    bool isCurrentlyTracing() const;
    /**
     * @brief Check if we can use output/input redirection with the currently debugged process
     */
    bool isRedirectableDebugee();

signals:
    void switchedThread();
    void switchedProcess();

    void attachedRemote(bool successfully);

    /**
     * emitted when debugTask started or finished running
     */
    void debugTaskStateChanged();

    void toggleDebugView();
    /**
     * @brief update all the widgets that are affected by rebasing in debug mode
     */
    void codeRebased();

private:
    Session *const session;

    bool currentlyDebugging = false;
    bool currentlyEmulating = false;
    bool currentlyTracing = false;
    bool currentlyRemoteDebugging = false;
    int currentlyAttachedToPID = -1;
    QString currentlyOpenFile;

    std::shared_ptr<RizinTask> debugTask;
    RizinTaskDialog *debugTaskDialog;

    RVA offsetPriorDebugging = RVA_INVALID;
};

#endif // DEBUGCONTROLLER_H