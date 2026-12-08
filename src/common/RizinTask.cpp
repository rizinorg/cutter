#include "RizinTask.h"

#include <rz_core.h>
#include <utility>

RizinTask::~RizinTask()
{
    if (task) {
        rz_core_task_decref(task);
    }
}

void RizinTask::startTask()
{
    rz_core_task_enqueue(&session->wrapper->core->tasks, task);
}

void RizinTask::breakTask()
{
    rz_core_task_break(&session->wrapper->core->tasks, task->id);
}

void RizinTask::joinTask()
{
    rz_core_task_join(&session->wrapper->core->tasks, nullptr, task->id);
}

void RizinTask::taskFinished()
{
    emit finished();
}

// RizinCmdTask

RizinCmdTask::RizinCmdTask(Session *session, const QString &cmd, bool transient)
    : RizinTask(session)
{
    auto rizin = session->lock();
    task = rz_core_cmd_task_new(
            rizin.core(), cmd.toLocal8Bit().constData(),
            static_cast<RzCoreCmdTaskFinished>(&RizinCmdTask::taskFinishedCallback), this);
    task->transient = transient;
    rz_core_task_incref(task);
}

RizinCmdTask::RizinCmdTask(const QString &cmd, bool transient)
    : RizinCmdTask(Session::instance(), cmd, transient)
{
}

void RizinCmdTask::taskFinishedCallback(const char *, void *user)
{
    reinterpret_cast<RizinCmdTask *>(user)->taskFinished();
}

QString RizinCmdTask::getResult()
{
    const char *res = rz_core_cmd_task_get_result(task);
    if (!res) {
        return nullptr;
    }
    return QString::fromUtf8(res);
}

CutterJson RizinCmdTask::getResultJson()
{
    const char *res = rz_core_cmd_task_get_result(task);
    if (!res) {
        return CutterJson();
    }
    char *copy = static_cast<char *>(rz_mem_alloc(strlen(res) + 1));
    strcpy(copy, res);
    auto rizin = session->lock();
    return rizin->parseJson("task", copy, nullptr);
}

const char *RizinCmdTask::getResultRaw()
{
    return rz_core_cmd_task_get_result(task);
}

// RizinFunctionTask

RizinFunctionTask::RizinFunctionTask(Session *session, std::function<void *(RzCore *)> fcn,
                                     bool transient)
    : RizinTask(session), fcn(std::move(fcn)), res(nullptr)
{
    auto rizin = session->lock();
    task = rz_core_function_task_new(
            rizin.core(), static_cast<RzCoreTaskFunction>(&RizinFunctionTask::runner), this);
    task->transient = transient;
    rz_core_task_incref(task);
}

RizinFunctionTask::RizinFunctionTask(std::function<void *(RzCore *)> fcn, bool transient)
    : RizinFunctionTask(Session::instance(), std::move(fcn), transient)
{
}

void *RizinFunctionTask::runner(RzCore *core, void *user)
{
    auto *task = reinterpret_cast<RizinFunctionTask *>(user);
    task->res = task->fcn(core);
    task->taskFinished();
    return nullptr;
}
