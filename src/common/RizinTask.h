#ifndef RZTASK_H
#define RZTASK_H

#include "core/Cutter.h"

#include <memory>

/**
 * @brief Base class for managing background tasks via the Rizin core task API
 */
class CUTTER_EXPORT RizinTask : public QObject
{
    Q_OBJECT

protected:
    Session *const session;
    RzCoreTask *task = nullptr;

    explicit RizinTask(Session *session) : session(session) {}
    void taskFinished();

public:
    using Ptr = std::shared_ptr<RizinTask>;

    virtual ~RizinTask();

    void startTask();
    void breakTask();
    void joinTask();

signals:
    void finished();
};

/**
 * @brief AsyncTask for executing individual Rizin commands and fetching their output
 */
class CUTTER_EXPORT RizinCmdTask : public RizinTask
{
    Q_OBJECT

private:
    static void taskFinishedCallback(const char *, void *user);

public:
    RizinCmdTask(Session *session, const QString &cmd, bool transient = true);
    CUTTER_DEPRECATED("Only for external plugins, pass the session explicitly")
    explicit RizinCmdTask(const QString &cmd, bool transient = true);

    QString getResult();
    CutterJson getResultJson();
    const char *getResultRaw();
};

class CUTTER_EXPORT RizinFunctionTask : public RizinTask
{
    Q_OBJECT

private:
    std::function<void *(RzCore *)> fcn;
    void *res;

    static void *runner(RzCore *core, void *user);

public:
    RizinFunctionTask(Session *session, std::function<void *(RzCore *)> fcn, bool transient = true);
    CUTTER_DEPRECATED("Only for external plugins, pass the session explicitly")
    explicit RizinFunctionTask(std::function<void *(RzCore *)> fcn, bool transient = true);

    void *getResult() { return res; }
};

#endif // RZTASK_H
