#include "CommandTask.h"

#include "Cutter.h"
#include "TempConfig.h"

CommandTask::CommandTask(Session *session, const QString &cmd, ColorMode colorMode)
    : session(session), cmd(cmd), colorMode(colorMode)
{
}

void CommandTask::runTask()
{
    TempConfig tempConfig(session);
    tempConfig.set("scr.color", colorMode);
    auto res = session->cmdTask(cmd);
    emit finished(res);
}
