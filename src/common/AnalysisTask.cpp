#include "common/AnalysisTask.h"

#include "core/sessions/Session.h"
#include "core/MainWindow.h"
#include "dialogs/InitialOptionsDialog.h"

#include <QCheckBox>
#include <QDebug>
#include <QJsonArray>

AnalysisTask::AnalysisTask(Session *session) : AsyncTask(), session(session) {}

AnalysisTask::~AnalysisTask() {}

void AnalysisTask::interrupt()
{
    AsyncTask::interrupt();
    session->interrupt();
}

QString AnalysisTask::getTitle() const
{
    auto rizin = session->lock();
    if (rizin->isFileLoaded()) {
        return tr("Initial Analysis");
    }
    return tr("Analyzing Program");
}

void AnalysisTask::runTask()
{
    auto rizin = session->lock();
    RzCore *core = rizin.core();

    int perms = RZ_PERM_RX;
    if (options.writeEnabled) {
        perms |= RZ_PERM_W;
        emit rizin->ioModeChanged();
    }

    // recursive mutex Demangle (must be before loadFile)
    rz_config_set_b(core->config, "bin.demangle", options.demangle);

    // Do not reload the file if already loaded
    const RzList *descs = rz_id_storage_list(core->io->files);
    if (rz_list_empty(descs) && options.filename.length()) {
        log(tr("Loading the file..."));
        openFailed = false;
        const bool fileLoaded =
                rizin->loadFile(options.filename, options.binLoadAddr, options.mapAddr, perms,
                                options.useVA, options.loadBinInfo, options.forceBinPlugin);
        if (!fileLoaded) {
            // Something wrong happened, fallback to open dialog
            openFailed = true;
            emit openFileFailed(tr("Could not open the file! Make sure the file exists and that "
                                   "you have the correct permissions."));
            interrupt();
            return;
        }

        // The file holds several binaries (e.g. fat Mach-O) and the user picked one in
        // SubBinarySelectorDialog. Switch to it by index: arch/bits alone can't tell apart
        // sub-binaries that differ only by machine.
        if (options.subBinIndex >= 0 && !rizin->selectSubBinary(options.subBinIndex)) {
            if (RzCoreFile *cf = rz_core_file_cur(core)) {
                rz_core_file_close(cf);
            }
            openFailed = true;
            emit openFileFailed(
                    tr("Could not load the selected binary from %1.").arg(options.filename));
            interrupt();
            return;
        }
    }

    // rz_core_bin_load might change asm.bits, so let's set that after the bin is loaded
    rizin->setCPU(options.arch, options.cpu, options.bits);

    if (isInterrupted()) {
        return;
    }

    if (!options.os.isNull()) {
        rz_config_set(core->config, "asm.os", options.os.toUtf8().constData());
    }

    if (!options.pdbFile.isNull()) {
        log(tr("Loading PDB file..."));
        rz_core_bin_pdb_load(core, options.pdbFile.toUtf8().constData());
    }

    if (rizin->getConfigb("bin.dbginfo.debuginfod")) {
        log(tr("Applying Dwarf..."));
        rz_core_bin_apply_dwarf(core, rz_bin_cur(core->bin));
    }

    if (isInterrupted()) {
        return;
    }

    if (!options.shellcode.isNull() && options.shellcode.size() / 2 > 0) {
        log(tr("Loading shellcode..."));
        rz_core_write_hexpair(core, core->offset, options.shellcode.toStdString().c_str());
    }

    if (options.endian != InitialOptions::Endianness::Auto) {
        rz_config_set_b(core->config, "cfg.bigendian",
                        options.endian == InitialOptions::Endianness::Big);
    }

    rz_flag_space_set(core->flags, "*");

    if (!options.script.isNull()) {
        log(tr("Executing script..."));
        rizin->loadScript(options.script);
    }

    if (isInterrupted()) {
        return;
    }

    if (!options.analysisCmd.empty()) {
        log(tr("Executing analysis..."));
        for (const CommandDescription &cmd : std::as_const(options.analysisCmd)) {
            if (isInterrupted()) {
                return;
            }
            log(cmd.translatedDescription());
            // use cmd instead of cmdRaw because commands can be unexpected
            rizin->cmd(cmd.command);
        }
        log(tr("Analysis complete!"));
    } else {
        log(tr("Skipping Analysis."));
    }
}
