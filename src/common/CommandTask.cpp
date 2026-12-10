#include "CommandTask.h"

#include "core/sessions/Session.h"

CommandTask::CommandTask(Session *session, const QString &cmd, ColorMode colorMode)
    : session(session), cmd(cmd), colorMode(colorMode)
{
}

void CommandTask::runTask()
{
    // cmdTask() needs the lock released while it runs, so TempConfig can't be used here
    const int oldColorMode = LOCK(session, {
        const int old = rizin->getConfigi("scr.color");
        rizin->setConfig("scr.color", colorMode);
        return old;
    });
    auto res = session->cmdTask(cmd);
    LOCK(session, { rizin->setConfig("scr.color", oldColorMode); });
    emit finished(res);
}
