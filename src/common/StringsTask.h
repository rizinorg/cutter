#ifndef STRINGSTASK_H
#define STRINGSTASK_H

#include "common/AsyncTask.h"
#include "core/sessions/Session.h"

/**
 * @brief AsyncTask for querying all strings in binary
 */
class StringsTask : public AsyncTask
{
    Q_OBJECT

public:
    StringsTask(Session *session, bool raw) : session(session), raw(raw) {}
    QString getTitle() const override { return tr("Searching for Strings"); }

signals:
    void stringSearchFinished(const QList<StringDescription> &strings);

protected:
    void runTask() override
    {
        auto strings = LOCK(session, { return rizin->getAllStrings(raw); });
        emit stringSearchFinished(strings);
    }

private:
    Session *session;
    bool raw;
};

#endif // STRINGSTASK_H
