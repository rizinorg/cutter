#include "common/RunScriptTask.h"

#include "core/MainWindow.h"
#include "core/sessions/Session.h"

RunScriptTask::RunScriptTask(Session *session) : AsyncTask(), session(session) {}

RunScriptTask::~RunScriptTask() {}

void RunScriptTask::interrupt()
{
    AsyncTask::interrupt();
    session->interrupt();
}

void RunScriptTask::runTask()
{
    if (!this->fileName.isNull()) {
        log(tr("Executing script..."));
        session->functionTask([&](RzCore *core) {
            rz_core_run_script(core, this->fileName.toUtf8().constData());
            return nullptr;
        });
        if (isInterrupted()) {
            return;
        }
    }
}
