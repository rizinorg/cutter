#include "common/RunScriptTask.h"

#include "core/Cutter.h"
#include "core/MainWindow.h"

RunScriptTask::RunScriptTask(CoreSession *session) : AsyncTask(), session(session) {}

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
