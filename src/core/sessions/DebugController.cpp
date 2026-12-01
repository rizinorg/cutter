#include "DebugController.h"

#include "RizinTask.h"
#include "RizinWrapper.h"
#include "Session.h"
#include "dialogs/RizinTaskDialog.h"

DebugController::DebugController(Session *session) : QObject(session), session(session)
{
    session->wrapper->setDebugStateProvider([this]() { return this->currentlyDebugging; },
                                            [this]() { return this->currentlyEmulating; });
}

void DebugController::setCurrentDebugThread(int tid)
{
    if (!session->asyncTask(
                [=](RzCore *core) {
                    rz_debug_select(core->dbg, core->dbg->pid, tid);
                    return (void *)nullptr;
                },
                debugTask)) {
        return;
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        emit session->wrapper->registersChanged();
        emit session->refreshCodeViews();
        emit session->wrapper->stackChanged();
        syncAndSeekProgramCounter();
        emit switchedThread();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::setCurrentDebugProcess(int pid)
{
    if (!currentlyDebugging
        || !session->asyncTask(
                [=](RzCore *core) {
                    rz_debug_select(core->dbg, pid, core->dbg->tid);
                    core->dbg->main_pid = pid;
                    return (void *)nullptr;
                },
                debugTask)) {
        return;
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        emit session->wrapper->registersChanged();
        emit session->refreshCodeViews();
        emit session->wrapper->stackChanged();
        emit session->wrapper->flagsChanged();
        syncAndSeekProgramCounter();
        emit switchedProcess();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::startDebug()
{
    {
        auto rizin = session->lock();
        if (!currentlyDebugging) {
            offsetPriorDebugging = rizin->getOffset();
        }
        currentlyOpenFile = rizin->getConfig("file.path");
    }

    if (!session->asyncTask(
                [](RzCore *core) {
                    rz_core_file_reopen_debug(core, "");
                    return nullptr;
                },
                debugTask)) {
        return;
    }

    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        delete debugTaskDialog;
        debugTask.reset();

        emit session->wrapper->registersChanged();
        if (!currentlyDebugging) {
            LOCK(session, { rizin->setConfig("asm.flags", false); });
            currentlyDebugging = true;
            emit toggleDebugView();
            emit session->refreshCodeViews();
        }

        emit session->wrapper->stackChanged();
        emit codeRebased();
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Starting native debug..."));
    debugTaskDialog->show();

    debugTask->startTask();
}

void DebugController::startEmulation()
{
    if (!currentlyDebugging) {
        auto rizin = session->lock();
        offsetPriorDebugging = rizin->getOffset();
    }

    // clear registers, init esil state, stack, progcounter at current seek
    session->asyncTask(
            [&](RzCore *core) {
                rz_core_analysis_esil_reinit(core);
                rz_core_analysis_esil_init_mem(core, nullptr, UT64_MAX, UT32_MAX);
                rz_core_analysis_esil_init_regs(core);
                return nullptr;
            },
            debugTask);

    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        delete debugTaskDialog;
        debugTask.reset();

        if (!currentlyDebugging || !currentlyEmulating) {
            {
                auto rizin = session->lock();
                // prevent register flags from appearing during debug/emul
                rizin->setConfig("asm.flags", false);
                // allows to view self-modifying code changes or other binary changes
                rizin->setConfig("io.cache", true);
            }

            currentlyDebugging = true;
            currentlyEmulating = true;
            emit toggleDebugView();
        }

        emit session->wrapper->registersChanged();
        emit session->wrapper->stackChanged();
        emit codeRebased();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Starting emulation..."));
    debugTaskDialog->show();

    debugTask->startTask();
}

void DebugController::attachRemote(const QString &uri)
{
    if (!currentlyDebugging) {
        auto rizin = session->lock();
        offsetPriorDebugging = rizin->getOffset();
    }

    // connect to a debugger with the given plugin
    if (!session->asyncTask(
                [&](RzCore *core) {
                    rz_config_set_b(core->config, "cfg.debug", true);
                    rz_core_file_reopen_remote_debug(core, uri.toStdString().c_str(), 0);
                    return nullptr;
                },
                debugTask)) {
        return;
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this, uri]() {
        delete debugTaskDialog;
        debugTask.reset();
        RVA pcValue;
        // Check if we actually connected
        bool connected = false;
        {
            auto rizin = session->lock();
            const RzList *descs = rz_id_storage_list(rizin.core()->io->files);
            RzListIter *it;
            RzIODesc *desc;
            CutterRzListForeach (descs, it, RzIODesc, desc) {
                const QString fileUri = QString(desc->uri);
                if (!fileUri.compare(uri)) {
                    connected = true;
                }
            }
            pcValue = rizin->getProgramCounterValue();
        }
        session->seekAndShow(pcValue);

        if (!connected) {
            emit attachedRemote(false);
            emit debugTaskStateChanged();
            return;
        }

        emit session->wrapper->registersChanged();
        if (!currentlyDebugging || !currentlyEmulating) {
            // prevent register flags from appearing during debug/emul
            LOCK(session, { rizin->setConfig("asm.flags", false); });
            currentlyDebugging = true;
            emit toggleDebugView();
        }

        currentlyRemoteDebugging = true;
        emit codeRebased();
        emit attachedRemote(true);
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Connecting to: ") + uri);
    debugTaskDialog->show();

    debugTask->startTask();
}

void DebugController::attachDebug(int pid)
{
    if (!currentlyDebugging) {
        auto rizin = session->lock();
        offsetPriorDebugging = rizin->getOffset();
    }

    if (!session->asyncTask(
                [&](RzCore *core) {
                    // cannot use setConfig because core is
                    // already locked, which causes a deadlock
                    rz_config_set_b(core->config, "cfg.debug", true);
                    auto uri = rz_str_newf("dbg://%d", pid);
                    if (currentlyOpenFile.isEmpty()) {
                        rz_core_file_open_load(core, uri, 0, RZ_PERM_R, false);
                    } else {
                        rz_core_file_reopen_remote_debug(core, uri, 0);
                    }
                    free(uri);
                    return nullptr;
                },
                debugTask)) {
        return;
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this, pid]() {
        delete debugTaskDialog;
        debugTask.reset();

        syncAndSeekProgramCounter();
        if (!currentlyDebugging || !currentlyEmulating) {
            {
                auto rizin = session->lock();
                // prevent register flags from appearing during debug/emul
                rizin->setConfig("asm.flags", false);
                currentlyOpenFile = rizin->getConfig("file.path");
            }
            currentlyDebugging = true;
            currentlyAttachedToPID = pid;
            emit toggleDebugView();
        }

        emit codeRebased();
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Attaching to process (") + QString::number(pid) + ")...");
    debugTaskDialog->show();

    debugTask->startTask();
}

void DebugController::suspendDebug()
{
    // emulation ignores breakTask(), so interrupt the core too
    // No lock: the running task holds it, and this only sets a flag
    if (currentlyEmulating && isDebugTaskInProgress()) {
        session->wrapper->raiseInterrupt();
    }
    debugTask->breakTask();
    debugTask->joinTask();
}

void DebugController::stopDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (debugTask) {
        suspendDebug();
    }

    currentlyDebugging = false;
    currentlyTracing = false;
    currentlyRemoteDebugging = false;
    emit debugTaskStateChanged();

    {
        auto rizin = session->lock();
        auto core = rizin.core();
        if (currentlyEmulating) {
            rz_core_analysis_esil_init_mem_del(core, nullptr, UT64_MAX, UT32_MAX);
            rz_core_analysis_esil_deinit(core);
            rizin->resetWriteCache();
            rz_core_debug_clear_register_flags(core);
            rz_core_analysis_esil_trace_stop(core);
            currentlyEmulating = false;
        } else {
            // ensure we have opened a file.
            if (core->io->desc) {
                rz_core_debug_process_close(core);
            }
            currentlyAttachedToPID = -1;
        }
        rizin->setConfig("asm.flags", true);
        rizin->setConfig("io.cache", false);
    }

    syncAndSeekProgramCounter();
    emit codeRebased();
    emit toggleDebugView();
    offsetPriorDebugging = LOCK(session, { return rizin->getOffset(); });
    emit debugTaskStateChanged();
}

void DebugController::syncAndSeekProgramCounter()
{
    const RVA offset = LOCK(session, { return rizin->getProgramCounterValue(); });
    session->seekAndShow(offset);
    emit session->wrapper->registersChanged();
}

void DebugController::continueDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_esil_step(core, UT64_MAX, "0", nullptr, false);
                        rz_core_reg_update_flags(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_debug_continue(core->dbg);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::continueBackDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_esil_continue_back(core);
                        rz_core_reg_update_flags(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_debug_continue_back(core->dbg);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::continueUntilDebug(ut64 offset)
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [=](RzCore *core) {
                        rz_core_esil_step(core, offset, nullptr, nullptr, false);
                        rz_core_reg_update_flags(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [=](RzCore *core) {
                        rz_core_debug_continue_until(core, offset);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }
    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });
    debugTask->startTask();
}

void DebugController::continueUntilCall()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_analysis_continue_until_call(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_debug_step_one(core, 0);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::continueUntilSyscall()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_analysis_continue_until_syscall(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_interrupt_break_push(
                                core->intr,
                                [](void *x) { rz_debug_stop(reinterpret_cast<RzDebug *>(x)); },
                                core->dbg);
                        rz_reg_arena_swap(core->dbg->reg, true);
                        rz_debug_continue_syscalls(core->dbg, nullptr, 0);
                        rz_interrupt_break_pop(core->intr);
                        rz_core_dbg_follow_seek_register(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::stepDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_esil_step(core, UT64_MAX, nullptr, nullptr, false);
                        rz_core_reg_update_flags(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_debug_step_one(core, 1);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::stepOverDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [&](RzCore *core) {
                        rz_core_analysis_esil_step_over(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        session->asyncTask(
                [](RzCore *core) {
                    rz_core_debug_step_over(core, 1);
                    rz_core_dbg_follow_seek_register(core);
                    return nullptr;
                },
                debugTask);
    }

    emit debugTaskStateChanged();
    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::stepOutDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    emit debugTaskStateChanged();
    session->asyncTask(
            [](RzCore *core) {
                rz_core_debug_step_until_frame(core);
                rz_core_dbg_follow_seek_register(core);
                return nullptr;
            },
            debugTask);

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

void DebugController::stepBackDebug()
{
    if (!currentlyDebugging) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_esil_step_back(core);
                        rz_core_reg_update_flags(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        session->asyncTask(
                [](RzCore *core) {
                    rz_core_debug_step_back(core, 1);
                    rz_core_dbg_follow_seek_register(core);
                    return nullptr;
                },
                debugTask);
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        debugTask.reset();
        syncAndSeekProgramCounter();
        emit session->refreshCodeViews();
        emit debugTaskStateChanged();
    });

    debugTask->startTask();
}

QStringList DebugController::getDebugPlugins()
{
    QStringList plugins;
    auto rizin = session->lock();
    CutterHtSP<RzDebugPlugin>(rizin.core()->dbg->plugins)
            .ForEach([&plugins](const char * /*k*/, const RzDebugPlugin *plugin) {
                plugins << plugin->name;
                return true;
            });
    return plugins;
}

QString DebugController::getActiveDebugPlugin()
{
    auto rizin = session->lock();
    return rizin->getConfig("dbg.backend");
}

void DebugController::setDebugPlugin(const QString &plugin)
{
    auto rizin = session->lock();
    rizin->setConfig("dbg.backend", plugin);
}

void DebugController::startTraceSession()
{
    if (!currentlyDebugging || currentlyTracing) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_analysis_esil_trace_start(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        core->dbg->session = rz_debug_session_new();
                        rz_debug_add_checkpoint(core->dbg);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        delete debugTaskDialog;
        debugTask.reset();

        currentlyTracing = true;
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Creating debug tracepoint..."));
    debugTaskDialog->show();

    debugTask->startTask();
}

bool DebugController::isDebugTaskInProgress()
{
    if (debugTask) {
        return true;
    }

    return false;
}

void DebugController::stopTraceSession()
{
    if (!currentlyDebugging || !currentlyTracing) {
        return;
    }

    if (currentlyEmulating) {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_core_analysis_esil_trace_stop(core);
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    } else {
        if (!session->asyncTask(
                    [](RzCore *core) {
                        rz_debug_session_free(core->dbg->session);
                        core->dbg->session = nullptr;
                        return nullptr;
                    },
                    debugTask)) {
            return;
        }
    }
    emit debugTaskStateChanged();

    connect(debugTask.get(), &RizinTask::finished, this, [this]() {
        delete debugTaskDialog;
        debugTask.reset();

        currentlyTracing = false;
        emit debugTaskStateChanged();
    });

    debugTaskDialog = new RizinTaskDialog(debugTask);
    debugTaskDialog->setBreakOnClose(true);
    debugTaskDialog->setAttribute(Qt::WA_DeleteOnClose);
    debugTaskDialog->setDesc(tr("Stopping debug session..."));
    debugTaskDialog->show();

    debugTask->startTask();
}

bool DebugController::isCurrentlyDebugging() const
{
    return currentlyDebugging;
}

bool DebugController::isCurrentlyEmulating() const
{
    return currentlyEmulating;
}

bool DebugController::isCurrentlyRemoteDebugging() const
{
    return currentlyRemoteDebugging;
}
bool DebugController::isCurrentlyTracing() const
{
    return currentlyTracing;
}

bool DebugController::isRedirectableDebugee()
{
    if (!currentlyDebugging || currentlyAttachedToPID != -1) {
        return false;
    }
    auto rizin = session->lock();
    // We are only able to redirect locally debugged unix processes
    return rizin->hasLocalUnixDebuggerIO();
}
