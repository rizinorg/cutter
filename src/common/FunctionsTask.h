#ifndef FUNCTIONSTASK_H
#define FUNCTIONSTASK_H

#include "common/AsyncTask.h"
#include "core/sessions/Session.h"

/**
 * @brief Async task for fetching functions through rizin
 */
class FunctionsTask : public AsyncTask
{
    Q_OBJECT

public:
    explicit FunctionsTask(Session *session) : session(session) {}
    QString getTitle() const override { return tr("Fetching Functions"); }

signals:
    void fetchFinished(const QList<FunctionDescription> &strings);

protected:
    void runTask() override
    {
        auto functions = LOCK(session, { return rizin->getAllFunctions(); });
        emit fetchFinished(functions);
    }

private:
    Session *session;
};

#endif // FUNCTIONSTASK_H
