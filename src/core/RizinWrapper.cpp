#include "RizinWrapper.h"

#include "CutterApplication.h"
#include "CutterDescriptions.h"
#include "common/Configuration.h"
#include "common/Json.h"
// #include "common/RizinTask.h"
#include "common/TempConfig.h"
#include "sessions/Session.h"
// #include "dialogs/MarkDialog.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QVector>

#include <cassert>
#include <climits>
#include <memory>
#include <rz_asm.h>
#include <rz_cmd.h>
#include <rz_socket.h>
#include <sdb.h>

// signals must go through post() so they are emitted after the session lock is released.
#undef emit
#define emit static_assert(false, "use post(&RizinWrapper::signal, args...) instead of emit");

#define RZ_JSON_KEY(name) static const QString name = QStringLiteral(#name)

namespace RJsonKey {
RZ_JSON_KEY(addr);
RZ_JSON_KEY(address);
RZ_JSON_KEY(addrs);
RZ_JSON_KEY(addr_end); // NOLINT
RZ_JSON_KEY(arrow);
RZ_JSON_KEY(baddr);
RZ_JSON_KEY(bind);
RZ_JSON_KEY(blocks);
RZ_JSON_KEY(blocksize);
RZ_JSON_KEY(bytes);
RZ_JSON_KEY(calltype);
RZ_JSON_KEY(cc);
RZ_JSON_KEY(classname);
RZ_JSON_KEY(code);
RZ_JSON_KEY(comment);
RZ_JSON_KEY(comments);
RZ_JSON_KEY(cost);
RZ_JSON_KEY(data);
RZ_JSON_KEY(description);
RZ_JSON_KEY(ebbs);
RZ_JSON_KEY(edges);
RZ_JSON_KEY(enabled);
RZ_JSON_KEY(entropy);
RZ_JSON_KEY(fcn_addr); // NOLINT
RZ_JSON_KEY(fcn_name); // NOLINT
RZ_JSON_KEY(fields);
RZ_JSON_KEY(file);
RZ_JSON_KEY(flag);
RZ_JSON_KEY(flags);
RZ_JSON_KEY(flagname);
RZ_JSON_KEY(format);
RZ_JSON_KEY(from);
RZ_JSON_KEY(functions);
RZ_JSON_KEY(graph);
RZ_JSON_KEY(haddr);
RZ_JSON_KEY(hw);
RZ_JSON_KEY(in_functions); // NOLINT
RZ_JSON_KEY(index);
RZ_JSON_KEY(jump);
RZ_JSON_KEY(laddr);
RZ_JSON_KEY(lang);
RZ_JSON_KEY(len);
RZ_JSON_KEY(length);
RZ_JSON_KEY(license);
RZ_JSON_KEY(methods);
RZ_JSON_KEY(name);
RZ_JSON_KEY(realname);
RZ_JSON_KEY(nargs);
RZ_JSON_KEY(nbbs);
RZ_JSON_KEY(nlocals);
RZ_JSON_KEY(offset);
RZ_JSON_KEY(opcode);
RZ_JSON_KEY(opcodes);
RZ_JSON_KEY(ordinal);
RZ_JSON_KEY(libname);
RZ_JSON_KEY(outdegree);
RZ_JSON_KEY(paddr);
RZ_JSON_KEY(path);
RZ_JSON_KEY(perm);
RZ_JSON_KEY(pid);
RZ_JSON_KEY(plt);
RZ_JSON_KEY(prot);
RZ_JSON_KEY(ref);
RZ_JSON_KEY(refs);
RZ_JSON_KEY(reg);
RZ_JSON_KEY(rwx);
RZ_JSON_KEY(section);
RZ_JSON_KEY(sections);
RZ_JSON_KEY(size);
RZ_JSON_KEY(stackframe);
RZ_JSON_KEY(status);
RZ_JSON_KEY(string);
RZ_JSON_KEY(strings);
RZ_JSON_KEY(symbols);
RZ_JSON_KEY(text);
RZ_JSON_KEY(to);
RZ_JSON_KEY(trace);
RZ_JSON_KEY(type);
RZ_JSON_KEY(uid);
RZ_JSON_KEY(vaddr);
RZ_JSON_KEY(value);
RZ_JSON_KEY(vsize);
}

#undef RZ_JSON_KEY

constexpr qreal markAlphaF = 0.5;

static void updateOwnedCharPtr(char *&variable, const QString &newValue)
{
    auto data = newValue.toUtf8();
    RZ_FREE(variable)
    variable = strdup(data.data());
}

static bool regSync(RzCore *core, RzRegisterType type, bool write)
{
    if (rz_core_is_debug(core)) {
        return rz_debug_reg_sync(core->dbg, type, write);
    }
    return true;
}

static void cutterREventCallback(RzEvent *, int type, void *user, void *data)
{
    auto core = reinterpret_cast<RizinWrapper *>(user);
    core->handleREvent(type, data);
}

RizinWrapper::RizinWrapper(QObject *parent) : QObject(parent)
{
    // TODO:
    initialize();
}

void RizinWrapper::initialize(bool loadPlugins)
{
    core = rz_core_new();

#if defined(MACOS_RZ_BUNDLED)
    auto app_path = QDir(QCoreApplication::applicationDirPath());
    app_path.cdUp();
    app_path.cd("Resources");
    qInfo() << "Setting Rizin prefix =" << app_path.absolutePath()
            << " for macOS Application Bundle.";
    rz_path_set_prefix(core->sys_path, app_path.absolutePath().toUtf8().constData());
#endif

    char **env = rz_sys_get_environ();
    core->io->envprofile = rz_run_get_environ_profile(env);
    rz_core_task_sync_begin(&core->tasks);

    rz_event_hook(core->ev, RZ_EVENT_ALL, cutterREventCallback, this);

    if (loadPlugins) {
        setConfig("cfg.plugins", true);
        rz_core_loadlibs(this->core, RZ_CORE_LOADLIBS_ALL);
    } else {
        setConfig("cfg.plugins", false);
    }
    // IMPLICIT rz_bin_iobind (core->bin, core->io);

    // Otherwise Rizin may ask the user for input and Cutter would freeze
    setConfig("scr.interactive", false);

    // Temporary workaround for https://github.com/rizinorg/rizin/issues/2741
    // Otherwise sometimes disassembly is truncated.
    // The blocksize here is a rather arbitrary value larger than the default 0x100.
    rz_core_block_size(core, 0x400);
}

void RizinWrapper::setDebugStateProvider(std::function<bool()> currentlyDebuggingCb,
                                         std::function<bool()> currentlyEmulatingCb)
{
    this->currentlyDebuggingCb = std::move(currentlyDebuggingCb);
    this->currentlyEmulatingCb = std::move(currentlyEmulatingCb);
}

RizinWrapper *RizinWrapper::instance()
{
    return Session::instance()->getWrapper();
}

bool RizinWrapper::registerDecompiler(Decompiler *decompiler)
{
    return static_cast<CutterApplication *>(qApp)->registerDecompiler(decompiler);
}

RzCoreLocked RizinWrapper::lock()
{
    return RzCoreLocked(qobject_cast<Session *>(parent()));
}

void RizinWrapper::triggerRefreshAll()
{
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
    QMetaObject::invokeMethod(qobject_cast<Session *>(parent()), "triggerRefreshAll",
                              Qt::QueuedConnection);
#else
    QMetaObject::invokeMethod(qobject_cast<Session *>(parent()), &Session::triggerRefreshAll,
                              Qt::QueuedConnection);
#endif
}

void *RizinWrapper::handleSleepBegin()
{
    return core ? rz_interrupt_sleep_begin(core->intr) : nullptr;
}

void RizinWrapper::handleSleepEnd(void *bed)
{
    if (core) {
        rz_interrupt_sleep_end(core->intr, bed);
    }
}

void RizinWrapper::interrupt()
{
    if (core) {
        rz_interrupt_set_breaked(core->intr, true);
    }
}

void RizinWrapper::raiseInterrupt()
{
    if (core) {
        rz_interrupt_raise(core->intr);
    }
}

RizinWrapper::~RizinWrapper()
{
    rz_core_task_sync_end(&core->tasks);
    rz_core_free(this->core);
}

QList<QString> RizinWrapper::sdbList(const QString &path)
{
    QList<QString> list = QList<QString>();
    const Sdb *root = sdb_ns_path(core->sdb, path.toUtf8().constData(), 0);
    if (root && root->ns) {
        for (const auto &nsi : CutterRzList<SdbNs>(root->ns)) {
            list << nsi->name;
        }
    }
    return list;
}

using PVectorPtr = std::unique_ptr<RzPVector, decltype(&rz_pvector_free)>;
static PVectorPtr makePVectorPtr(RzPVector *vec)
{
    return { vec, rz_pvector_free };
}

static bool foreachKeysCb(void *user, const SdbKv *kv)
{
    auto list = reinterpret_cast<QList<QString> *>(user);
    *list << kv->base.key;
    return true;
}

QList<QString> RizinWrapper::sdbListKeys(const QString &path)
{

    QList<QString> list = QList<QString>();
    Sdb *root = sdb_ns_path(core->sdb, path.toUtf8().constData(), 0);
    if (root) {
        sdb_foreach(root, foreachKeysCb, &list);
    }
    return list;
}

QString RizinWrapper::sdbGet(const QString &path, const QString &key)
{

    Sdb *db = sdb_ns_path(core->sdb, path.toUtf8().constData(), 0);
    if (db) {
        const char *val = sdb_const_get(db, key.toUtf8().constData());
        if (val && *val) {
            return val;
        }
    }
    return QString();
}

bool RizinWrapper::sdbSet(const QString &path, const QString &key, const QString &val)
{

    Sdb *db = sdb_ns_path(core->sdb, path.toUtf8().constData(), 1);
    if (!db) {
        return false;
    }
    return sdb_set(db, key.toUtf8().constData(), val.toUtf8().constData());
}

QString RizinWrapper::getRegisterName(const QString &registerRole)
{
    if (!currentlyDebugging()) {
        return "";
    }
    return rz_reg_get_name_by_type(getReg(), registerRole.toUtf8().constData());
}

RVA RizinWrapper::getProgramCounterValue()
{
    if (currentlyDebugging()) {
        return rz_core_reg_getv_by_role_or_name(core, "PC");
    }
    return RVA_INVALID;
}

void RizinWrapper::setRegister(const QString &regName, const QString &regValue)
{
    if (!currentlyDebugging()) {
        return;
    }

    const ut64 val = rz_num_math(core->num, regValue.toUtf8().constData());
    rz_core_reg_assign_sync(core, getReg(), regSync, regName.toUtf8().constData(), val);
    post(&RizinWrapper::registersChanged);
    post(&RizinWrapper::refreshCodeViews);
}

QString RizinWrapper::sanitizeStringForCommand(QString s)
{
    static const QRegularExpression regexp(";|@");
    return s.replace(regexp, QStringLiteral("_"));
}

QString RizinWrapper::cmd(const char *str)
{

    const RVA offset = core->offset;
    char *res = rz_core_cmd_str(core, str);
    QString o = fromOwnedCharPtr(res);

    if (offset != core->offset) {
        updateSeek();
    }
    return o;
}

QString RizinWrapper::getFunctionExecOut(const std::function<bool(RzCore *)> &fcn, const RVA addr)
{

    const RVA offset = core->offset;
    seekSilent(addr);
    QString o = {};
    rz_cons_push(core->cons);
    const bool isPipe = core->is_pipe;
    core->is_pipe = true;

    if (!fcn(core)) {
        core->is_pipe = isPipe;
        rz_cons_pop(core->cons);
        goto clean_return;
    }

    core->is_pipe = isPipe;
    rz_cons_filter(core->cons);
    o = rz_cons_get_buffer(core->cons);

    rz_cons_pop(core->cons);
    rz_cons_echo(core->cons, nullptr);

clean_return:
    if (offset != core->offset) {
        seekSilent(offset);
    }
    return o;
}

bool RizinWrapper::hasLocalUnixDebuggerIO() const
{
    const RzList *descs = rz_id_storage_list(core->io->files);
    RzListIter *it;
    RzIODesc *desc;
    CutterRzListForeach (descs, it, RzIODesc, desc) {
        const QString uri = QString(desc->uri);
        if (uri.contains("ptrace") || uri.contains("mach")) {
            return true;
        }
    }
    return false;
}

void RizinWrapper::setProfileDirectives(const QString &directives)
{
    QString file = getConfig("dbg.profile");
    if (file.isEmpty()) {
        char *tempPath = rz_file_temp("rz-run");
        file = QString::fromUtf8(tempPath);
        free(tempPath);
        setConfig("dbg.profile", file);
    }

    const QByteArray fileNameBytes = file.toUtf8();
    QByteArray directiveBytes = directives.toUtf8();

    const char *pathPtr = fileNameBytes.constData();
    rz_file_dump(pathPtr, reinterpret_cast<const ut8 *>(directiveBytes.data()),
                 static_cast<int>(directiveBytes.size()), 0);
    rz_file_dump(pathPtr, reinterpret_cast<const ut8 *>("\n"), 1, 1);
}

void RizinWrapper::setRegisterProfile(const QString &profile)
{

    rz_reg_set_profile_string(core->dbg->reg, profile.toUtf8().constData());
    post(&RizinWrapper::registersChanged);
}

QString RizinWrapper::convertGdbProfile(const QString &profilePath)
{
    return QString::fromUtf8(rz_reg_parse_gdb_profile(profilePath.toUtf8().constData()));
}

QString RizinWrapper::getRegisterProfile()
{

    const RzReg *reg = core->dbg->reg;
    if (reg && reg->reg_profile_str) {
        return QString::fromUtf8(reg->reg_profile_str);
    }
    return QString();
}

QString RizinWrapper::cmdRawAt(const char *cmd, RVA address)
{
    QString res;
    const RVA oldOffset = getOffset();
    seekSilent(address);

    res = cmdRaw(cmd);

    seekSilent(oldOffset);
    return res;
}

QString RizinWrapper::cmdRaw(const char *cmd)
{
    const QString res;

    return rz_core_cmd_str(core, cmd);
}

CutterJson RizinWrapper::cmdj(const char *str)
{
    char *res;
    {

        res = rz_core_cmd_str(core, str);
    }

    return parseJson("cmdj", res, str);
}

CutterJson RizinWrapper::parseJson(const char *name, char *res, const char *cmd)
{
    if (RZ_STR_ISEMPTY(res)) {
        return CutterJson();
    }

    RzJson *doc = rz_json_parse(res); // NOLINT

    if (!doc) {
        if (cmd) {
            RZ_LOG_ERROR("%s: Failed to parse JSON for command \"%s\"\n%s\n", name, cmd, res);
        } else {
            RZ_LOG_ERROR("%s: Failed to parse JSON %s\n", name, res);
        }
        RZ_LOG_ERROR("%s: %s\n", name, res);
    }

    return CutterJson(doc, std::make_shared<CutterJsonOwner>(doc, res));
}

QStringList RizinWrapper::autocomplete(const QString &cmd, RzLinePromptType promptType)
{
    RzLineBuffer buf;
    const int c = snprintf(buf.data, sizeof(buf.data), "%s", cmd.toUtf8().constData());
    if (c < 0) {
        return {};
    }
    buf.index = buf.length = std::min((int)(sizeof(buf.data) - 1), c);

    RzLineNSCompletionResult *compr = rz_core_autocomplete_rzshell(core, &buf, promptType);

    QStringList r;
    auto optslen = rz_pvector_len(&compr->options);
    r.reserve(optslen);
    for (size_t i = 0; i < optslen; i++) {
        r.push_back(QString::fromUtf8(
                reinterpret_cast<const char *>(rz_pvector_at(&compr->options, i))));
    }
    rz_line_ns_completion_result_free(compr);

    return r;
}

/**
 * @brief Helper to make every IO map writable.
 *
 * For files opened in write mode. The maps are created from the bin segments, which usually aren't
 * writable.
 */
static void addWritePermToMaps(RzCore *core)
{
    const RzPVector *maps = rz_io_maps(core->io);
    for (auto map : CutterPVector<RzIOMap>(maps)) {
        map->perm |= RZ_PERM_W;
    }
}

bool RizinWrapper::loadFile(const QString &path, ut64 baddr, ut64 mapaddr, int perms, int va,
                            bool loadbin, const QString &forceBinPlugin)
{

    RzCoreFile *f;
    rz_config_set_i(core->config, "io.va", va);

    f = rz_core_file_open(core, path.toUtf8().constData(), perms, mapaddr);
    if (!f) {
        eprintf("rz_core_file_open failed\n");
        return false;
    }

    if (!forceBinPlugin.isNull()) {
        rz_bin_force_plugin(rz_core_get_bin(core), forceBinPlugin.toUtf8().constData());
    }

    if (loadbin && va) {
        if (!rz_core_bin_load(core, path.toUtf8().constData(), baddr)) {
            eprintf("CANNOT GET RBIN INFO\n");
        }
    } else if (!loadbin) {
        // without bin info nothing maps the file, so map all of it like `rizin -n` does
        RzIODesc *desc = rz_io_desc_get(core->io, f->fd);
        if (desc) {
            rz_io_map_new(core->io, desc->fd, desc->perm, 0, mapaddr == RVA_INVALID ? 0 : mapaddr,
                          rz_io_desc_size(desc));
        }
    }

    auto iod = core->io ? core->io->desc : nullptr;
    auto debug =
            core->file && iod && (core->file->fd == iod->fd) && iod->plugin && iod->plugin->isdbg;

    if (!debug && rz_flag_get(core->flags, "entry0")) {
        const ut64 addr = rz_num_math(core->num, "entry0");
        rz_core_seek_and_save(core, addr, true);
    }

    if (perms & RZ_PERM_W) {
        addWritePermToMaps(core);
    }

    rz_cons_flush(core->cons);
    fflush(stdout);
    return true;
}

bool RizinWrapper::tryFile(const QString &path, bool rw)
{
    if (path.isEmpty()) {
        // opening no file is always possible
        return true;
    }

    // clear info from previous fails
    rz_interrupt_break_clear(core->intr);
    RzCoreFile *cf;
    int flags = RZ_PERM_R;
    if (rw) {
        flags = RZ_PERM_RW;
    }
    cf = rz_core_file_open(core, path.toUtf8().constData(), flags, 0LL);
    if (!cf) {
        return false;
    }

    rz_core_file_close(cf);

    return true;
}

QList<SubBinaryDescription> RizinWrapper::getSubBinaries(const QString &path)
{
    QList<SubBinaryDescription> result;

    const QByteArray pathUtf8 = path.toUtf8();
    RzBuffer *buf = rz_buf_new_mmap(pathUtf8.constData(), RZ_PERM_R, 0, nullptr);
    if (!buf) {
        return result;
    }
    RzBin *bin = rz_bin_new();
    if (!bin) {
        rz_buf_free(buf);
        return result;
    }

    bool isContainer = false;
    CutterHtSP<RzBinXtrPlugin>(bin->binxtrs)
            .ForEach([&](const char * /*k*/, const RzBinXtrPlugin *xtr) {
                isContainer = xtr->check_buffer && xtr->check_buffer(buf);
                // stop at the first match
                return !isContainer;
            });
    if (!isContainer) {
        rz_bin_free(bin);
        rz_buf_free(buf);
        return result;
    }

    // A fresh RzBin has extractor plugins disabled; turn them on so
    // fat Mach-O and similar containers are split into their parts.
    bin->use_xtr = true;

    RzBinOptions opt;
    rz_bin_options_init(&opt, -1, 0, 0, false);
    opt.filename = pathUtf8.constData();

    RzBinFile *bf = rz_bin_open_buf(bin, buf, &opt);
    if (bf && bf->curxtr && bf->xtr_data) {
        int index = -1;
        RzListIter *it;
        RzBinXtrData *data;
        CutterRzListForeach (bf->xtr_data, it, RzBinXtrData, data) {
            // index is the position in xtr_data, so count skipped entries too
            index++;
            if (!data || !data->metadata || !data->metadata->arch) {
                continue;
            }
            SubBinaryDescription desc;
            desc.index = index;
            desc.arch = QString::fromUtf8(data->metadata->arch);
            desc.bits = data->metadata->bits;
            desc.machine = QString::fromUtf8(data->metadata->machine);
            desc.offset = data->offset;
            desc.size = data->size;
            desc.bigEndian = data->metadata->big_endian;
            result << desc;
        }
    }

    rz_bin_free(bin);
    rz_buf_free(buf);
    return result;
}

bool RizinWrapper::selectSubBinary(int index)
{
    RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf || !bf->xtr_data) {
        return false;
    }
    auto data = reinterpret_cast<RzBinXtrData *>(rz_list_get_n(bf->xtr_data, index));
    if (!data || !data->metadata) {
        return false;
    }
    if (data->loaded) {
        return true;
    }
    // drop the maps and extra files (reloc vfiles, zeroed maps) of the object loaded by default
    if (RzCoreFile *cf = rz_core_file_find_by_fd(core, bf->fd)) {
        while (!rz_pvector_empty(&cf->maps)) {
            auto map = reinterpret_cast<RzIOMap *>(
                    rz_pvector_at(&cf->maps, rz_pvector_len(&cf->maps) - 1));
            rz_io_map_del(core->io, map->id);
        }
        while (!rz_pvector_empty(&cf->extra_files)) {
            rz_io_desc_close(reinterpret_cast<RzIODesc *>(
                    rz_pvector_at(&cf->extra_files, rz_pvector_len(&cf->extra_files) - 1)));
        }
    }

    // same steps as the `obs` in rizin, drop the flags of the object loaded by default,
    // load the chosen one and apply its info
    rz_flag_reset_obj_flags(core->flags, nullptr);
    if (!rz_bin_file_set_xtr_data_as_current_obj(core->bin, bf, &data->obj_opts, data)
        || !rz_bin_file_set_obj(bf, bf->o) || !rz_bin_set_cur_binfile(core->bin, bf)
        || !rz_core_bin_apply_all_info(core, bf)) {
        return false;
    }

    // loadFile() made the maps of the default object writable, do the same for the new ones
    RzIODesc *desc = rz_io_desc_get(core->io, bf->fd);
    if (desc && (desc->perm & RZ_PERM_W)) {
        addWritePermToMaps(core);
    }
    return true;
}

bool RizinWrapper::mapFile(const QString &path, RVA mapaddr)
{

    const RVA addr = mapaddr != RVA_INVALID ? mapaddr : 0;
    const ut64 baddr = rz_bin_get_baddr(core->bin);
    if (rz_core_file_open(core, path.toUtf8().constData(), RZ_PERM_RX, addr)) {
        rz_core_bin_load(core, path.toUtf8().constData(), baddr);
    } else {
        return false;
    }
    return true;
}

void RizinWrapper::renameFunction(const RVA offset, const QString &newName)
{

    if (!rz_core_analysis_function_rename(core, offset, newName.toStdString().c_str())) {
        return;
    }
    // rizin might trim the name or may change it, so report the name it gave the function
    const RzAnalysisFunction *function = rz_analysis_get_function_at(core->analysis, offset);
    post(&RizinWrapper::functionRenamed, offset,
         function ? QString::fromUtf8(function->name) : newName);
}

void RizinWrapper::delFunction(RVA addr)
{

    rz_core_analysis_undefine(core, addr);
    post(&RizinWrapper::functionsChanged);
}

void RizinWrapper::renameFlag(const QString &old_name, const QString &new_name)
{

    RzFlagItem *flag = rz_flag_get(core->flags, old_name.toStdString().c_str());
    if (!flag) {
        return;
    }
    const QString name = sanitizeStringForCommand(new_name);
    rz_flag_rename(core->flags, flag, name.toStdString().c_str());
    post(&RizinWrapper::flagsChanged);
}

void RizinWrapper::renameFunctionVariable(const QString &newName, const QString &oldName,
                                          RVA functionAddress)
{

    RzAnalysisFunction *function = rz_analysis_get_function_at(core->analysis, functionAddress);
    RzAnalysisVar *variable =
            rz_analysis_function_get_var_byname(function, oldName.toUtf8().constData());
    if (variable) {
        rz_analysis_var_rename(variable, newName.toUtf8().constData(), true);
    }
    post(&RizinWrapper::refreshCodeViews);
}

void RizinWrapper::delFlag(RVA addr)
{

    rz_flag_unset_off(core->flags, addr);
    post(&RizinWrapper::flagsChanged);
}

void RizinWrapper::delFlag(const QString &name)
{

    rz_flag_unset_name(core->flags, name.toStdString().c_str());
    post(&RizinWrapper::flagsChanged);
}

CutterRzIter<RzCoreDecodedBytes> RizinWrapper::getRzCoreDecodedBytesSingle(RVA addr)
{

    ut8 buf[128];
    rz_io_read_at_mapped(core->io, addr, buf, sizeof(buf));

    // Warning! only safe to use with stack buffer, due to instruction count being 1
    RzIterator it = {};
    rz_core_analysis_bytes(core, addr, buf, sizeof(buf), 1, &it);

    return CutterRzIter<RzCoreDecodedBytes>(it);
}

QString RizinWrapper::getInstructionBytes(RVA addr)
{
    auto cdb = getRzCoreDecodedBytesSingle(addr);
    return cdb ? cdb->bytes : "";
}

QString RizinWrapper::getInstructionOpcode(RVA addr)
{
    auto cdb = getRzCoreDecodedBytesSingle(addr);
    return cdb ? cdb->opcode : "";
}

void RizinWrapper::editInstruction(RVA addr, const QString &inst, bool fillWithNops)
{

    if (fillWithNops) {
        rz_core_write_assembly_fill(core, addr, inst.trimmed().toStdString().c_str());
    } else {
        rz_core_write_assembly(core, addr, inst.trimmed().toStdString().c_str());
    }
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::nopInstruction(RVA addr)
{

    {
        auto seek = seekTemp(addr);
        rz_core_hack(core, "nop");
    }
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::jmpReverse(RVA addr)
{

    {
        auto seek = seekTemp(addr);
        rz_core_hack(core, "recj");
    }
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::editBytes(RVA addr, const QString &bytes)
{

    rz_core_write_hexpair(core, addr, bytes.toUtf8().constData());
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::editBytesEndian(RVA addr, const QString &bytes)
{

    const ut64 value = rz_num_math(core->num, bytes.toUtf8().constData());
    if (core->num->nc.errors) {
        return;
    }
    rz_core_write_value_at(core, addr, value, 0);
    post(&RizinWrapper::stackChanged);
}

void RizinWrapper::setToCode(RVA addr)
{

    rz_meta_del(core->analysis, RZ_META_TYPE_STRING, core->offset, 1);
    rz_meta_del(core->analysis, RZ_META_TYPE_DATA, core->offset, 1);
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::setAsString(RVA addr, int size, StringTypeFormats type)
{
    if (addr == RVA_INVALID) {
        return;
    }

    RzStrEnc encoding;
    switch (type) {
    case StringTypeFormats::None: {
        encoding = RZ_STRING_ENC_GUESS;
        break;
    }
    case StringTypeFormats::ASCII_LATIN1: {
        encoding = RZ_STRING_ENC_8BIT;
        break;
    }
    case StringTypeFormats::UTF8: {
        encoding = RZ_STRING_ENC_UTF8;
        break;
    }
    default:
        return;
    }

    // Do we need this? Right clicking to open context menu seeks to the address anyways?
    // Keyboard shortcuts also function on current address
    /* seekAndShow(addr); */

    rz_core_meta_string_add(core, addr, size, encoding, nullptr);
    post(&RizinWrapper::instructionChanged, addr);
}

void RizinWrapper::removeString(RVA addr)
{
    rz_meta_del(core->analysis, RZ_META_TYPE_STRING, addr, 1);
    post(&RizinWrapper::instructionChanged, addr);
}

QString RizinWrapper::getString(RVA addr)
{

    return getString(addr, core->blocksize,
                     rz_str_guess_encoding_from_buffer(core->block, core->blocksize));
}

QString RizinWrapper::getString(RVA addr, uint64_t len, RzStrEnc encoding, bool escape_nl)
{

    RzStrStringifyOpt opt = {};
    opt.buffer = core->block;
    opt.length = len;
    opt.encoding = encoding;
    opt.escape_nl = escape_nl;
    auto seek = seekTemp(addr);
    return fromOwnedCharPtr(rz_str_stringify_raw_buffer(&opt, nullptr));
}

QString RizinWrapper::getMetaString(RVA addr)
{

    return rz_meta_get_string(core->analysis, RZ_META_TYPE_STRING, addr);
}

void RizinWrapper::setToData(RVA addr, int size, int repeat)
{
    if (size <= 0 || repeat <= 0) {
        return;
    }

    RVA address = addr;
    for (int i = 0; i < repeat; ++i, address += size) {
        rz_meta_set(core->analysis, RZ_META_TYPE_DATA, address, size, nullptr);
    }
    post(&RizinWrapper::instructionChanged, addr);
}

int RizinWrapper::sizeofDataMeta(RVA addr)
{
    ut64 size = 0;

    rz_meta_get_at(core->analysis, addr, RZ_META_TYPE_DATA, &size);
    return (int)size;
}

void RizinWrapper::setComment(RVA addr, const QString &cmt)
{

    rz_meta_set_string(core->analysis, RZ_META_TYPE_COMMENT, addr, cmt.toStdString().c_str());
    post(&RizinWrapper::commentsChanged, addr);
}

void RizinWrapper::delComment(RVA addr)
{

    rz_meta_del(core->analysis, RZ_META_TYPE_COMMENT, addr, 1);
    post(&RizinWrapper::commentsChanged, addr);
}

QString RizinWrapper::getCommentAt(RVA addr)
{

    return rz_meta_get_string(core->analysis, RZ_META_TYPE_COMMENT, addr);
}

void RizinWrapper::setImmediateBase(const QString &rzBaseName, RVA offset)
{
    if (offset == RVA_INVALID) {
        offset = getOffset();
    }

    const int base =
            static_cast<int>(rz_num_base_of_string(core->num, rzBaseName.toUtf8().constData()));
    rz_analysis_hint_set_immbase(core->analysis, offset, base);
    post(&RizinWrapper::instructionChanged, offset);
}

void RizinWrapper::setCurrentBits(int bits, RVA offset)
{
    if (offset == RVA_INVALID) {
        offset = getOffset();
    }

    rz_analysis_hint_set_bits(core->analysis, offset, bits);
    post(&RizinWrapper::instructionChanged, offset);
}

void RizinWrapper::applyStructureOffset(const QString &structureOffset, RVA offset)
{
    if (offset == RVA_INVALID) {
        offset = getOffset();
    }

    {

        auto seek = seekTemp(offset);
        rz_core_analysis_hint_set_offset(core, structureOffset.toUtf8().constData());
    }
    post(&RizinWrapper::instructionChanged, offset);
}

void RizinWrapper::seekSilent(ut64 offset)
{

    if (offset == RVA_INVALID) {
        return;
    }
    rz_core_seek(core, offset, true);
}

void RizinWrapper::seek(ut64 offset)
{
    // Slower than using the API, but the API is not complete
    // which means we either have to duplicate code from rizin
    // here, or refactor rizin API.

    if (offset == RVA_INVALID) {
        return;
    }

    const RVA oOffset = core->offset;
    rz_core_seek_and_save(core, offset, true);
    if (oOffset != core->offset) {
        updateSeek();
    }
}

void RizinWrapper::seek(const QString &thing)
{

    const ut64 addr = rz_num_math(core->num, thing.toUtf8().constData());
    if (core->num->nc.errors) {
        return;
    }
    rz_core_seek_and_save(core, addr, true);
    updateSeek();
}

void RizinWrapper::seekPrev()
{

    rz_core_seek_undo(core);
    updateSeek(SeekHistoryType::Undo);
}

void RizinWrapper::seekNext()
{

    rz_core_seek_redo(core);
    updateSeek(SeekHistoryType::Redo);
}

void RizinWrapper::updateSeek(SeekHistoryType type)
{
    post(&RizinWrapper::seekChanged, getOffset(), type);
}

RVA RizinWrapper::prevOpAddr(RVA startAddr, int count)
{

    return rz_core_prevop_addr_force(core, startAddr, count);
}

RVA RizinWrapper::nextOpAddr(RVA startAddr, int count)
{

    auto seek = seekTemp(startAddr);
    auto consumed =
            rz_core_analysis_ops_size(core, core->offset, core->block, (int)core->blocksize, count);

    const RVA addr = startAddr + consumed;
    return addr;
}

RVA RizinWrapper::getOffset()
{
    return core->offset;
}

void RizinWrapper::applySignature(const QString &filepath)
{
    int oldCnt, newCnt;
    const char *arch = rz_config_get(core->config, "asm.arch");
    const ut8 expectedArch = rz_core_flirt_arch_from_name(arch);
    if (expectedArch == RZ_FLIRT_SIG_ARCH_ANY && filepath.endsWith(".sig", Qt::CaseInsensitive)) {
        post(&RizinWrapper::log, LogLevel::Warning, tr("Signatures"),
             tr("Cannot apply signature file because the requested arch is not "
                "supported by .sig "
                "files"));
        return;
    }
    oldCnt = rz_flag_count(core->flags, "flirt");
    if (rz_sign_flirt_apply(core->analysis, filepath.toStdString().c_str(), expectedArch)) {
        newCnt = rz_flag_count(core->flags, "flirt");
        post(&RizinWrapper::log, LogLevel::Info, tr("Signatures"),
             tr("Found %1 matching signatures!").arg(newCnt - oldCnt));
        return;
    }
    post(&RizinWrapper::log, LogLevel::Warning, tr("Signatures"),
         tr("Failed to apply signature file!\nPlease check the console for more details."));
}

void RizinWrapper::createSignature(const QString &filepath)
{
    ut32 nModules = 0;
    if (!rz_core_flirt_create_file(core, filepath.toStdString().c_str(), &nModules)) {
        post(&RizinWrapper::log, LogLevel::Warning, tr("Signatures"),
             tr("Cannot create signature file (check the console for more details)."));
        return;
    }
    post(&RizinWrapper::log, LogLevel::Info, tr("Signatures"),
         tr("Written %1 signatures to %2.").arg(nModules).arg(filepath));
}

bool RizinWrapper::isValidInputNumValue(const QString &expression)
{
    return rz_is_valid_input_num_value(core ? core->num : nullptr, expression.toUtf8().constData());
}

ut64 RizinWrapper::math(const QString &expr)
{
    return rz_num_math(core ? core->num : nullptr, expr.toUtf8().constData());
}

ut64 RizinWrapper::num(const QString &expr)
{
    return rz_num_get(core ? core->num : nullptr, expr.toUtf8().constData());
}

QString RizinWrapper::itoa(ut64 num, int rdx)
{
    return QString::number(num, rdx);
}

void RizinWrapper::setConfig(const char *k, const char *v)
{
    rz_config_set(core->config, k, v);
}

void RizinWrapper::setConfig(const QString &k, const char *v)
{
    rz_config_set(core->config, k.toUtf8().constData(), v);
}

void RizinWrapper::setConfig(const char *k, const QString &v)
{
    rz_config_set(core->config, k, v.toUtf8().constData());
}

AddressTypeHint RizinWrapper::getAddressType(RVA addr)
{
    if (functionIn(addr)) {
        return AddressTypeHint::Function;
    }

    auto section = getSectionAtAddress(addr);
    if (section.name.isEmpty()) {
        return AddressTypeHint::Unknown;
    }

    if (section.perm.contains('x', Qt::CaseInsensitive)) {
        return AddressTypeHint::Code;
    }
    if (section.perm.contains('r', Qt::CaseInsensitive)
        || section.perm.contains('w', Qt::CaseInsensitive)) {
        return AddressTypeHint::Data;
    }

    return AddressTypeHint::Unknown;
}

void RizinWrapper::setConfig(const char *k, int v)
{

    rz_config_set_i(core->config, k, static_cast<ut64>(v));
}

void RizinWrapper::setConfig(const char *k, ut64 v)
{

    rz_config_set_integer(core->config, k, v);
}

void RizinWrapper::setConfig(const char *k, bool v)
{

    if (rz_config_node_get(core->config, k)) {
        rz_config_set_i(core->config, k, v ? 1 : 0);
    } else {
        rz_config_set_bool(core->config, k, v);
    }
}

void RizinWrapper::setConfig(const char *k, const RzInterval &itv)
{

    rz_config_set_interval(core->config, k, itv);
}

void RizinWrapper::setConfig(const char *k, const QStringList &list)
{
    RzSetS *set = rz_set_s_new(HT_STR_DUP);
    if (!set) {
        return;
    }
    for (const QString &str : list) {
        rz_set_s_add(set, str.toUtf8().constData());
    }
    rz_config_set_set(core->config, k, set);
    rz_set_s_free(set);
}

int RizinWrapper::getConfigi(const char *k)
{

    return static_cast<int>(rz_config_get_i(core->config, k));
}

ut64 RizinWrapper::getConfigut64(const char *k)
{

    return rz_config_get_i(core->config, k);
}

bool RizinWrapper::getConfigb(const char *k)
{
    if (rz_config_node_get(core->config, k)) {
        return rz_config_get_i(core->config, k) != 0;
    }
    return rz_config_get_bool(core->config, k);
}

RzInterval RizinWrapper::getConfigItv(const char *k)
{

    return rz_config_get_interval(core->config, k);
}

QSet<QString> RizinWrapper::getConfigSet(const char *k)
{
    RzSetS *set = rz_config_get_set(core->config, k);
    QSet<QString> res = convertRzSetS(set);
    rz_set_s_free(set);
    return res;
}

QString RizinWrapper::getConfigDescription(const char *k)
{

    const RzConfigNode *node = rz_config_node_get(core->config, k);
    return node ? QString(node->desc) : QString("Unrecognized configuration key");
}

QString RizinWrapper::getConfig(const char *k)
{

    if (rz_config_node_get(core->config, k)) {
        return { rz_config_get(core->config, k) };
    }
    char *value = rz_config_get_as_string(core->config, k);
    const QString result = QString::fromUtf8(value);
    free(value);
    return result;
}

QSet<QString> RizinWrapper::getConfigOptions(const char *k)
{
    const RzConfigNode *node = rz_config_node_get(core->config, k);
    if (!(node && node->options)) {
        return {};
    }
    RzIterator rzIt = {};
    rz_set_s_as_iter(node->options, &rzIt);

    QSet<QString> res;
    for (auto it = CutterRzIter<const char *>(rzIt); it; ++it) {
        res << QString::fromUtf8(*it);
    }
    return res;
}

void RizinWrapper::setConfig(const char *k, const QVariant &v)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    const int typeId = v.typeId();

    if (typeId == QMetaType::Type::Bool) {
        setConfig(k, v.toBool());
    } else if (typeId == QMetaType::Type::Int) {
        setConfig(k, v.toInt());
    } else if (typeId == qMetaTypeId<RzInterval>()) {
        setConfig(k, v.value<RzInterval>());
    } else if (typeId == QMetaType::Type::QStringList) {
        setConfig(k, v.toStringList());
    } else {
        setConfig(k, v.toString());
    }
#else
    switch (v.type()) {
    case QVariant::Type::Bool:
        setConfig(k, v.toBool());
        break;
    case QVariant::Type::Int:
        setConfig(k, v.toInt());
        break;
    case QVariant::Type::StringList: {
        setConfig(QString::fromUtf8(k), v.toStringList());
        break;
    }
    default:
        if (v.userType() == qMetaTypeId<RzInterval>()) {
            setConfig(k, v.value<RzInterval>());
        } else {
            setConfig(k, v.toString());
        }
        break;
    }
#endif
}

void RizinWrapper::setCPU(const QString &arch, const QString &cpu, int bits)
{
    if (arch != nullptr) {
        setConfig("asm.arch", arch);
    }
    if (cpu != nullptr) {
        setConfig("asm.cpu", cpu);
    }
    setConfig("asm.bits", bits);
}

void RizinWrapper::setEndianness(bool big)
{
    setConfig("cfg.bigendian", big);
}

QByteArray RizinWrapper::assemble(const QString &code)
{

    RzAsmCode *ac = rz_asm_massemble(core->rasm, code.toUtf8().constData());
    QByteArray res;
    if (ac && ac->bytes) {
        res = QByteArray(reinterpret_cast<const char *>(ac->bytes), ac->len);
    }
    rz_asm_code_free(ac);
    return res;
}

QString RizinWrapper::disassemble(const QByteArray &data)
{

    RzAsmCode *ac = rz_asm_mdisassemble(core->rasm, reinterpret_cast<const ut8 *>(data.constData()),
                                        data.length());
    QString code;
    if (ac && ac->assembly) {
        code = QString::fromUtf8(ac->assembly);
    }
    rz_asm_code_free(ac);
    return code;
}

QString RizinWrapper::disassembleSingleInstruction(RVA addr)
{
    auto cdb = getRzCoreDecodedBytesSingle(addr);
    return QString(cdb->disasm).simplified();
}

RzAnalysisFunction *RizinWrapper::functionIn(ut64 addr)
{

    RzAnalysisFunction *fcn = rz_analysis_get_function_at(core->analysis, addr); // NOLINT
    if (fcn) {
        return fcn;
    }
    RzList *fcns = rz_analysis_get_functions_in(core->analysis, addr);
    fcn = !rz_list_empty(fcns) ? reinterpret_cast<RzAnalysisFunction *>(rz_list_first_val(fcns))
                               : nullptr;
    rz_list_free(fcns);
    return fcn;
}

RzAnalysisFunction *RizinWrapper::functionAt(ut64 addr)
{

    return rz_analysis_get_function_at(core->analysis, addr);
}

RVA RizinWrapper::getFunctionStart(RVA addr)
{
    const RzAnalysisFunction *fcn = this->functionIn(addr);
    return fcn ? fcn->addr : RVA_INVALID;
}

QString RizinWrapper::getFunctionDisassembly(RVA addr)
{
    auto *function = functionIn(addr);
    if (!function) {
        return {};
    }

    const RVA start = rz_analysis_function_min_addr(function);
    const ut64 size = rz_analysis_function_linear_size(function);
    // Match Rizin's pdf guard against large gaps between blocks.
    const ut64 maxSize = rz_analysis_function_realsize(function) + 4096;
    if (start == RVA_INVALID || size == 0 || size > maxSize || size > INT_MAX) {
        return {};
    }

    TempConfig config;
    config.set("asm.lines", false);
    return getFunctionExecOut(
            [start, size, function](RzCore *core) {
                ut8 *buf = static_cast<ut8 *>(malloc(size));
                if (!buf) {
                    return false;
                }
                if (!rz_io_read_at_mapped(core->io, start, buf, size)) {
                    free(buf);
                    return false;
                }
                RzCoreDisasmOptions options = {};
                options.cbytes = 1;
                options.function = function;
                rz_core_print_disasm(core, start, buf, size, size, nullptr, &options);
                free(buf);
                return true;
            },
            start);
}

RVA RizinWrapper::getFunctionEnd(RVA addr)
{
    const RzAnalysisFunction *fcn = this->functionIn(addr);
    return fcn ? fcn->addr : RVA_INVALID;
}

RVA RizinWrapper::getLastFunctionInstruction(RVA addr)
{
    const RzAnalysisFunction *fcn = this->functionIn(addr);
    if (!fcn) {
        return RVA_INVALID;
    }
    auto *lastBB = static_cast<RzAnalysisBlock *>(rz_pvector_tail(fcn->bbs));
    return lastBB ? rz_analysis_block_get_op_addr(lastBB, lastBB->ninstr - 1) : RVA_INVALID;
}

QString RizinWrapper::flagAt(RVA addr, bool getClosestFlag)
{

    // rz_flag_get_at and rz_flag_get_i can return different
    // flags for addresses containing multiple flags, so we must use rz_flag_get_i here
    // instead of setting rz_flag_get_at's "closest" argument to false
    const RzFlagItem *f = getClosestFlag ? rz_flag_get_at(core->flags, addr, true)
                                         : rz_flag_get_i(core->flags, addr);
    if (!f) {
        return {};
    }
    return core->flags->realnames && f->realname ? f->realname : f->name;
}

void RizinWrapper::createFunctionAt(RVA addr)
{
    createFunctionAt(addr, "");
}

void RizinWrapper::createFunctionAt(RVA addr, QString name)
{
    if (!name.isEmpty() && !name.isNull()) {
        static const QRegularExpression regExp("[^a-zA-Z0-9_.]");
        name.remove(regExp);
    }

    const bool analyzeRecursively = rz_config_get_i(core->config, "analysis.calls");
    rz_core_analysis_function_add(core, name.toStdString().c_str(), addr, analyzeRecursively);
    post(&RizinWrapper::functionsChanged);
}

RVA RizinWrapper::getOffsetJump(RVA addr)
{
    auto cdb = getRzCoreDecodedBytesSingle(addr);
    return cdb ? cdb->an_op.jump : RVA_INVALID;
}

CutterJson RizinWrapper::getSignatureInfo()
{
    RzBinFile *cur = rz_bin_cur(core->bin);
    const RzBinPlugin *plg = rz_bin_file_cur_plugin(cur);
    if (!plg || !plg->signature) {
        return {};
    }
    char *signature = plg->signature(cur, true);
    if (!signature) {
        return {};
    }
    return parseJson("signature", signature, nullptr);
}

bool RizinWrapper::existsFileInfo()
{

    RzBinObject *bobj = rz_bin_cur_object(core->bin);
    if (!bobj) {
        return false;
    }
    const RzBinInfo *info = rz_bin_object_get_info(bobj);
    if (!(info && info->rclass)) {
        return false;
    }
    return strncmp("pe", info->rclass, 2) == 0 || strncmp("elf", info->rclass, 3) == 0;
}

// TODO: move to anony namespace?
// Utility function to check if a telescoped item exists and add it with prefixes to the desc
static inline const QString appendVar(QString &dst, const QString &val, const QString &prepend_val,
                                      const QString &append_val)
{
    if (!val.isEmpty()) {
        dst += prepend_val + val + append_val;
    }
    return val;
}

RefDescription RizinWrapper::formatRefDesc(const std::shared_ptr<AddrRefs> &refItem)
{
    RefDescription desc;

    if (refItem->addr == RVA_INVALID) {
        return desc;
    }

    const QString str = refItem->string;
    if (!str.isEmpty()) {
        desc.ref = str;
        desc.refColor = ConfigColor("comment");
    } else {
        std::shared_ptr<const AddrRefs> cursor(refItem);
        QString type, string;
        while (true) {
            desc.ref += " ->";
            appendVar(desc.ref, cursor->reg, " @", "");
            appendVar(desc.ref, cursor->mapname, " (", ")");
            appendVar(desc.ref, cursor->section, " (", ")");
            appendVar(desc.ref, cursor->fcn, " ", "");
            type = appendVar(desc.ref, cursor->type, " ", "");
            appendVar(desc.ref, cursor->perms, " ", "");
            appendVar(desc.ref, cursor->asmOp, " \"", "\"");
            string = appendVar(desc.ref, cursor->string, " ", "");
            if (!string.isNull()) {
                // There is no point in adding ascii and addr info after a string
                break;
            }
            if (cursor->hasValue) {
                appendVar(desc.ref, rzAddressString(cursor->value), " ", "");
            }
            if (!cursor->ref) {
                break;
            }
            cursor = cursor->ref;
        }

        // Set the ref's color according to the last item type
        if (type == "ascii" || !string.isEmpty()) {
            desc.refColor = ConfigColor("comment");
        } else if (type == "program") {
            desc.refColor = ConfigColor("fname");
        } else if (type == "library") {
            desc.refColor = ConfigColor("floc");
        } else if (type == "stack") {
            desc.refColor = ConfigColor("offset");
        }
    }

    return desc;
}

RzReg *RizinWrapper::getReg()
{
    if (currentlyDebugging() && currentlyEmulating()) {
        return rz_analysis_get_reg(core->analysis);
    } else if (currentlyDebugging()) {
        return core->dbg->reg;
    }
    return rz_analysis_get_reg(core->analysis);
}

QList<RegisterRef> RizinWrapper::getRegisterRefs(int depth)
{
    QList<RegisterRef> ret;
    if (!currentlyDebugging()) {
        return ret;
    }

    RzList *ritems = rz_core_reg_filter_items_sync(core, getReg(), regSync, nullptr);
    if (!ritems) {
        return ret;
    }
    RzListIter *it;
    RzRegItem *ri;
    CutterRzListForeach (ritems, it, RzRegItem, ri) {
        RegisterRef reg;
        reg.value = rz_reg_get_value(getReg(), ri);
        reg.ref = getAddrRefs(reg.value, depth);
        reg.name = ri->name;
        ret.append(reg);
    }
    rz_list_free(ritems);
    return ret;
}

QList<AddrRefs> RizinWrapper::getStack(int size, int depth)
{
    QList<AddrRefs> stack;
    if (!currentlyDebugging()) {
        return stack;
    }

    const RVA addr = rz_core_reg_getv_by_role_or_name(core, "SP");
    if (addr == RVA_INVALID) {
        return stack;
    }

    const int base = rz_asm_get_bits(core->rasm);
    for (int i = 0; i < size; i += base / 8) {
        if ((base == 32 && addr + i >= UT32_MAX) || (base == 16 && addr + i >= UT16_MAX)) {
            break;
        }

        stack.append(getAddrRefs(addr + i, depth));
    }

    return stack;
}

AddrRefs RizinWrapper::getAddrRefs(RVA addr, int depth)
{
    AddrRefs refs;
    if (depth < 1 || addr == UT64_MAX) {
        refs.addr = RVA_INVALID;
        return refs;
    }

    const int bits = rz_asm_get_bits(core->rasm);
    QByteArray buf = QByteArray();
    const ut64 type = rz_core_analysis_address(core, addr);

    refs.addr = addr;

    // Search for the section the addr is in, avoid duplication for heap/stack with type
    if (!(type & RZ_ANALYSIS_ADDR_TYPE_HEAP || type & RZ_ANALYSIS_ADDR_TYPE_STACK)) {
        // Attempt to find the address within a map
        const RzDebugMap *map = rz_debug_map_get(core->dbg, addr);
        if (map && map->name && map->name[0]) {
            refs.mapname = map->name;
        }

        const RzBinSection *sect = rz_bin_get_section_at(rz_bin_cur_object(core->bin), addr, true);
        if (sect && sect->name[0]) {
            refs.section = sect->name;
        }
    }

    // Check if the address points to a register
    const RzFlagItem *fi = rz_flag_get_i(core->flags, addr);
    if (fi) {
        const RzRegItem *r = rz_reg_get(getReg(), fi->name, -1);
        if (r) {
            refs.reg = r->name;
        }
    }

    // Attempt to find the address within a function
    const RzAnalysisFunction *fcn = rz_analysis_get_fcn_in(core->analysis, addr, 0);
    if (fcn) {
        refs.fcn = fcn->name;
    }

    // Update type and permission information
    if (type != 0) {
        if (type & RZ_ANALYSIS_ADDR_TYPE_HEAP) {
            refs.type = "heap";
        } else if (type & RZ_ANALYSIS_ADDR_TYPE_STACK) {
            refs.type = "stack";
        } else if (type & RZ_ANALYSIS_ADDR_TYPE_PROGRAM) {
            refs.type = "program";
        } else if (type & RZ_ANALYSIS_ADDR_TYPE_LIBRARY) {
            refs.type = "library";
        } else if (type & RZ_ANALYSIS_ADDR_TYPE_ASCII) {
            refs.type = "ascii";
        } else if (type & RZ_ANALYSIS_ADDR_TYPE_SEQUENCE) {
            refs.type = "sequence";
        }

        QString perms = "";
        if (type & RZ_ANALYSIS_ADDR_TYPE_READ) {
            perms += "r";
        }
        if (type & RZ_ANALYSIS_ADDR_TYPE_WRITE) {
            perms += "w";
        }
        if (type & RZ_ANALYSIS_ADDR_TYPE_EXEC) {
            RzAsmOp op;
            buf.resize(32);
            perms += "x";
            // Instruction disassembly
            rz_io_read_at_mapped(core->io, addr, reinterpret_cast<unsigned char *>(buf.data()),
                                 buf.size());
            rz_asm_set_pc(core->rasm, addr);
            rz_asm_disassemble(core->rasm, &op, reinterpret_cast<unsigned char *>(buf.data()),
                               buf.size());
            refs.asmOp = rz_asm_op_get_asm(&op);
        }

        if (!perms.isEmpty()) {
            refs.perms = perms;
        }
    }

    // Try to telescope further if depth permits it
    if ((type & RZ_ANALYSIS_ADDR_TYPE_READ)) {
        buf.resize(64);
        const ut32 *n32 = reinterpret_cast<ut32 *>(buf.data());
        const ut64 *n64 = reinterpret_cast<ut64 *>(buf.data());
        rz_io_read_at_mapped(core->io, addr, reinterpret_cast<unsigned char *>(buf.data()),
                             buf.size());
        const ut64 n = (bits == 64) ? *n64 : *n32;
        // The value of the next address will serve as an indication that there's more to
        // telescope if we have reached the depth limit
        refs.value = n;
        refs.hasValue = true;
        if (depth && n != addr && !(type & RZ_ANALYSIS_ADDR_TYPE_EXEC)) {
            // Make sure we aren't telescoping the same address
            const AddrRefs ref = getAddrRefs(n, depth - 1);
            if (!ref.type.isNull()) {
                // If the dereference of the current pointer is an ascii character we
                // might have a string in this address
                if (ref.type.contains("ascii")) {
                    buf.resize(128);
                    rz_io_read_at_mapped(core->io, addr,
                                         reinterpret_cast<unsigned char *>(buf.data()), buf.size());
                    QString strVal = QString(buf);
                    // Indicate that the string is longer than the printed value
                    if (strVal.size() == buf.size()) {
                        strVal += "...";
                    }
                    refs.string = strVal;
                }
                refs.ref = std::make_shared<AddrRefs>(ref);
            }
        }
    }
    return refs;
}

QVector<Chunk> RizinWrapper::getHeapChunks(RVA arena_addr)
{

    QVector<Chunk> chunksVector;
    ut64 mArena;

    if (!arena_addr) {
        // if arena_addr is zero get base address of main arena
        RzList *arenas = rz_heap_arenas_list(core);
        if (arenas->length == 0) {
            rz_list_free(arenas);
            return chunksVector;
        }
        mArena = (reinterpret_cast<RzArenaListItem *>(rz_list_first_val(arenas)))->addr;
        rz_list_free(arenas);
    } else {
        mArena = arena_addr;
    }

    // Get chunks using api and store them in a chunks_vector
    RzList *chunks = rz_heap_chunks_list(core, mArena);
    RzListIter *iter;
    RzHeapChunkListItem *data;
    CutterRzListForeach (chunks, iter, RzHeapChunkListItem, data) {
        Chunk chunk;
        chunk.offset = data->addr;
        chunk.size = (int)data->size;
        chunk.status = QString(data->status);
        chunksVector.append(chunk);
    }

    rz_list_free(chunks);
    return chunksVector;
}

int RizinWrapper::getArchBits()
{

    return core->dbg->bits;
}

QVector<Arena> RizinWrapper::getArenas()
{

    QVector<Arena> arenaVector;

    // get arenas using API and store them in arena_vector
    RzList *arenas = rz_heap_arenas_list(core);
    RzListIter *iter;
    RzArenaListItem *data;
    CutterRzListForeach (arenas, iter, RzArenaListItem, data) {
        Arena arena;
        arena.offset = data->addr;
        arena.type = QString(data->type);
        arena.lastRemainder = data->arena->last_remainder;
        arena.top = data->arena->top;
        arena.next = data->arena->next;
        arena.nextFree = data->arena->next_free;
        arena.systemMem = data->arena->system_mem;
        arena.maxSystemMem = data->arena->max_system_mem;
        arenaVector.append(arena);
    }

    rz_list_free(arenas);
    return arenaVector;
}

RzHeapChunkSimple *RizinWrapper::getHeapChunk(ut64 addr)
{

    return rz_heap_chunk(core, addr);
}

QVector<RzHeapBin *> RizinWrapper::getHeapBins(ut64 arena_addr)
{

    QVector<RzHeapBin *> binsVector;

    MallocState *arena = rz_heap_get_arena(core, arena_addr);
    if (!arena) {
        return binsVector;
    }

    // get small, large, unsorted bins
    for (int i = 0; i <= RZ_GLIBC_NBINS - 2; i++) {
        RzHeapBin *bin = rz_heap_bin_content(core, arena, i, arena_addr);
        if (!bin) {
            continue;
        }
        if (!rz_list_length(bin->chunks)) {
            rz_heap_bin_free(bin);
            continue;
        }
        binsVector.append(bin);
    }
    // get fastbins
    for (int i = 0; i < 10; i++) {
        RzHeapBin *bin = rz_heap_fastbin_content(core, arena, i);
        if (!bin) {
            continue;
        }
        if (!rz_list_length(bin->chunks)) {
            rz_heap_bin_free(bin);
            continue;
        }
        binsVector.append(bin);
    }
    // get tcache bins
    const RzList *tcacheBins = rz_heap_tcache_content(core, arena_addr);
    RzListIter *iter;
    RzHeapBin *bin;
    CutterRzListForeach (tcacheBins, iter, RzHeapBin, bin) {
        if (!bin) {
            continue;
        }
        if (!rz_list_length(bin->chunks)) {
            rz_heap_bin_free(bin);
            continue;
        }
        binsVector.append(bin);
    }
    return binsVector;
}

bool RizinWrapper::writeHeapChunk(RzHeapChunkSimple *chunk_simple)
{

    return rz_heap_write_chunk(core, chunk_simple);
}

QList<VariableDescription> RizinWrapper::getVariables(RVA at)
{
    QList<VariableDescription> ret;

    const RzAnalysisFunction *fcn = functionIn(at);
    if (!fcn) {
        return ret;
    }
    for (auto var : CutterPVector<RzAnalysisVar>(&fcn->vars)) {
        VariableDescription desc;
        desc.storageType = var->storage.type;
        if (!var->name || !var->type) {
            continue;
        }
        desc.name = QString::fromUtf8(var->name);
        char *tn = rz_type_as_string(rz_analysis_get_type_db(core->analysis), var->type);
        if (!tn) {
            continue;
        }
        desc.type = QString::fromUtf8(tn);
        rz_mem_free(tn);

        if (char *v = rz_core_analysis_var_display(core, var, false)) {
            desc.value = QString::fromUtf8(v).trimmed();
            rz_mem_free(v);
        }

        ret.push_back(desc);
    }
    return ret;
}

QList<GlobalDescription> RizinWrapper::getAllGlobals()
{

    RzListIter *it;

    QList<GlobalDescription> ret;

    RzAnalysisVarGlobal *glob;
    if (core && core->analysis) {
        const RzTypeDB *typedb = rz_analysis_get_type_db(core->analysis);
        if (typedb) {
            const RzList *globals = rz_analysis_var_global_get_all(core->analysis);
            CutterRzListForeach (globals, it, RzAnalysisVarGlobal, glob) {
                const char *gtype = rz_type_as_string(typedb, glob->type);
                if (!gtype) {
                    continue;
                }
                GlobalDescription global;
                global.addr = glob->addr;
                global.name = QString(glob->name);
                global.type = QString(gtype);
                ret << global;
            }
        }
    }

    return ret;
}

QVector<RegisterRefValueDescription> RizinWrapper::getRegisterRefValues()
{
    QVector<RegisterRefValueDescription> result;

    RzList *ritems = rz_core_reg_filter_items_sync(core, getReg(), regSync, nullptr);
    if (!ritems) {
        return result;
    }
    RzListIter *it;
    RzRegItem *ri;
    CutterRzListForeach (ritems, it, RzRegItem, ri) {
        RegisterRefValueDescription desc;
        desc.name = ri->name;
        const ut64 value = rz_reg_get_value(getReg(), ri);
        desc.value = "0x" + QString::number(value, 16);
        desc.ref = rz_core_analysis_hasrefs(core, value, RZ_OUTPUT_MODE_STANDARD);
        result.push_back(desc);
    }
    rz_list_free(ritems);
    return result;
}

RegisterRefValueDescription RizinWrapper::getRegisterRefValue(const QString &regName)
{
    RegisterRefValueDescription desc;

    RzRegItem *ri = rz_reg_get(getReg(), regName.toUtf8().constData(), -1);
    if (!ri) {
        return desc;
    }
    desc.name = ri->name;
    const ut64 value = rz_reg_get_value(getReg(), ri);
    desc.value = rzAddressString(value);
    desc.ref = rz_core_analysis_hasrefs(core, value, RZ_OUTPUT_MODE_STANDARD);
    return desc;
}

void RizinWrapper::toggleBreakpoint(RVA addr)
{
    rz_core_debug_breakpoint_toggle(core, addr);
    post(&RizinWrapper::breakpointsChanged, addr);
}

void RizinWrapper::addBreakpoint(const BreakpointDescription &config)
{
    RzBreakpointItem *breakpoint = nullptr;
    int watchpointProt = 0;
    if (config.hw) {
        watchpointProt = config.permission & ~(RZ_PERM_X);
    }

    auto address = config.addr;
    const char *module = nullptr;
    QByteArray moduleNameData;
    if (config.type == BreakpointDescription::Named) {
        address = this->math(config.positionExpression);
    } else if (config.type == BreakpointDescription::Module) {
        address = 0;
        moduleNameData = config.positionExpression.toUtf8();
        module = moduleNameData.data();
    }
    breakpoint = rz_debug_bp_add(core->dbg, address, config.size, config.hw, (watchpointProt != 0),
                                 watchpointProt, module, config.moduleDelta);
    if (!breakpoint) {
        post(&RizinWrapper::log, LogLevel::Error, tr("Breakpoint error"),
             tr("Failed to create breakpoint"));
        return;
    }
    if (config.type == BreakpointDescription::Named) {
        updateOwnedCharPtr(breakpoint->expr, config.positionExpression);
    }

    if (config.hw) {
        breakpoint->size = config.size;
    }
    if (config.type == BreakpointDescription::Named) {
        updateOwnedCharPtr(breakpoint->name, config.positionExpression);
    }

    const int index = std::find(core->dbg->bp->bps_idx,
                                core->dbg->bp->bps_idx + core->dbg->bp->bps_idx_count, breakpoint)
            - core->dbg->bp->bps_idx;

    breakpoint->enabled = config.enabled;
    if (config.trace) {
        setBreakpointTrace(index, config.trace);
    }
    if (!config.condition.isEmpty()) {
        updateOwnedCharPtr(breakpoint->cond, config.condition);
    }
    if (!config.command.isEmpty()) {
        updateOwnedCharPtr(breakpoint->data, config.command);
    }
    post(&RizinWrapper::breakpointsChanged, breakpoint->addr);
}

void RizinWrapper::updateBreakpoint(int index, const BreakpointDescription &config)
{

    if (auto bp = rz_bp_get_index(core->dbg->bp, index)) {
        rz_bp_del(core->dbg->bp, bp->addr);
    }
    // Delete by index currently buggy,
    // required for breakpoints with non address based position
    // rz_bp_del_index(core->dbg->bp, index);
    addBreakpoint(config);
}

void RizinWrapper::delBreakpoint(RVA addr)
{

    rz_bp_del(core->dbg->bp, addr);
    post(&RizinWrapper::breakpointsChanged, addr);
}

void RizinWrapper::delAllBreakpoints()
{

    rz_bp_del_all(core->dbg->bp);
    post(&RizinWrapper::refreshCodeViews);
}

void RizinWrapper::enableBreakpoint(RVA addr)
{

    rz_bp_enable(core->dbg->bp, addr, true, 1);
    post(&RizinWrapper::breakpointsChanged, addr);
}

void RizinWrapper::disableBreakpoint(RVA addr)
{

    rz_bp_enable(core->dbg->bp, addr, false, 1);
    post(&RizinWrapper::breakpointsChanged, addr);
}

void RizinWrapper::setBreakpointTrace(int index, bool enabled)
{

    RzBreakpointItem *bpi = rz_bp_get_index(core->dbg->bp, index);
    bpi->trace = enabled;
}

static BreakpointDescription breakpointDescriptionFromRizin(int index, rz_bp_item_t *bpi)
{
    BreakpointDescription bp;
    bp.addr = bpi->addr;
    bp.index = index;
    bp.size = bpi->size;
    if (bpi->expr) {
        bp.positionExpression = bpi->expr;
        bp.type = BreakpointDescription::Named;
    }
    bp.name = bpi->name;
    bp.permission = bpi->perm;
    bp.command = bpi->data;
    bp.condition = bpi->cond;
    bp.hw = bpi->hw;
    bp.trace = bpi->trace;
    bp.enabled = bpi->enabled;
    return bp;
}

int RizinWrapper::breakpointIndexAt(RVA addr)
{

    return rz_bp_get_index_at(core->dbg->bp, addr);
}

BreakpointDescription RizinWrapper::getBreakpointAt(RVA addr)
{

    const int index = rz_bp_get_index_at(core->dbg->bp, addr);
    auto bp = rz_bp_get_index(core->dbg->bp, index);
    if (bp) {
        return breakpointDescriptionFromRizin(index, bp);
    }
    return BreakpointDescription();
}

QList<BreakpointDescription> RizinWrapper::getBreakpoints()
{

    QList<BreakpointDescription> ret;
    // TODO: use higher level API, don't touch rizin bps_idx directly
    for (int i = 0; i < core->dbg->bp->bps_idx_count; i++) {
        if (auto bpi = core->dbg->bp->bps_idx[i]) {
            ret.push_back(breakpointDescriptionFromRizin(i, bpi));
        }
    }

    return ret;
}

QList<RVA> RizinWrapper::getBreakpointsAddresses()
{
    QList<RVA> bpAddresses;
    for (const BreakpointDescription &bp : getBreakpoints()) {
        bpAddresses << bp.addr;
    }

    return bpAddresses;
}

QList<RVA> RizinWrapper::getBreakpointsInFunction(RVA funcAddr)
{
    QList<RVA> allBreakpoints = getBreakpointsAddresses();
    QList<RVA> functionBreakpoints;

    // Use std manipulations to take only the breakpoints that belong to this function
    std::copy_if(allBreakpoints.begin(), allBreakpoints.end(),
                 std::back_inserter(functionBreakpoints),
                 [this, funcAddr](RVA BPadd) { return getFunctionStart(BPadd) == funcAddr; });
    return functionBreakpoints;
}

bool RizinWrapper::isBreakpoint(const QList<RVA> &breakpoints, RVA addr)
{
    return breakpoints.contains(addr);
}

QList<ThreadDescription> RizinWrapper::getProcessThreads(int pid)
{

    auto dbg = core->dbg;
    if (!dbg || !dbg->cur || !dbg->cur->threads) {
        return {};
    }
    RzList *list = core->dbg->cur->threads(dbg, pid != -1 ? pid : dbg->pid);
    RzListIter *iter;
    RzDebugPid *p;
    QList<ThreadDescription> ret;

    CutterRzListForeach (list, iter, RzDebugPid, p) {
        ThreadDescription proc;

        proc.current = dbg->tid == p->pid;
        proc.ppid = p->ppid;
        proc.pid = p->pid;
        proc.uid = p->uid;
        proc.status = static_cast<RzDebugPidState>(p->status);
        proc.path = p->path;
        proc.pc = p->pc;
        proc.tls = p->tls;

        ret << proc;
    }
    rz_list_free(list);
    return ret;
}

QList<ProcessDescription> RizinWrapper::getProcesses(int pid)
{

    auto dbg = core->dbg;
    if (!dbg || !dbg->cur || !dbg->cur->threads) {
        return {};
    }
    RzList *list = core->dbg->cur->pids(dbg, pid >= 0 ? pid : dbg->pid);
    RzListIter *iter;
    RzDebugPid *p;
    QList<ProcessDescription> ret;

    CutterRzListForeach (list, iter, RzDebugPid, p) {
        ProcessDescription proc;

        proc.current = core->dbg->pid == p->pid;
        proc.ppid = p->ppid;
        proc.pid = p->pid;
        proc.uid = p->uid;
        proc.status = static_cast<RzDebugPidState>(p->status);
        proc.path = p->path;

        ret << proc;
    }
    rz_list_free(list);
    return ret;
}

QList<MemoryMapDescription> RizinWrapper::getMemoryMap()
{

    RzList *list0 = rz_debug_map_list(core->dbg, false);
    RzList *list1 = rz_debug_map_list(core->dbg, true);
    rz_list_join(list0, list1);
    QList<MemoryMapDescription> ret;
    RzListIter *it;
    RzDebugMap *map;
    CutterRzListForeach (list0, it, RzDebugMap, map) {
        MemoryMapDescription memMap;

        memMap.name = map->name;
        memMap.fileName = map->file;
        memMap.addrStart = map->addr;
        memMap.addrEnd = map->addr_end;
        memMap.type = map->user ? "u" : "s";
        memMap.permission = rz_str_rwx_i(map->perm);

        ret << memMap;
    }

    return ret;
}

void RizinWrapper::getRegs()
{
    this->regs = {};
    const RzList *rs = rz_reg_get_list(getReg(), RZ_REG_TYPE_ANY);
    if (!rs) {
        return;
    }
    for (const auto &r : CutterRzList<RzRegItem>(rs)) {
        this->regs.push_back(r->name);
    }
}

void RizinWrapper::setSettings()
{
    setConfig("scr.interactive", false);

    setConfig("hex.pairs", false);
    setConfig("asm.xrefs", false);

    setConfig("asm.tabs.once", true);
    setConfig("asm.flags.middle", 2);

    setConfig("analysis.hasnext", false);
    setConfig("asm.lines.call", false);

    // Colors
    setConfig("scr.color", COLOR_MODE_DISABLED);

    // Don't show hits
    setConfig("search.flags", false);
}

QList<RVA> RizinWrapper::getSeekHistory()
{

    QList<RVA> ret;
    RzListIter *it;
    RzCoreSeekItem *undo;
    const RzList *list = rz_core_seek_list(core);
    CutterRzListForeach (list, it, RzCoreSeekItem, undo) {
        ret << undo->offset;
    }

    return ret;
}

QStringList RizinWrapper::getAsmPluginNames()
{

    QStringList ret;
    CutterHtSP<RzAsmPlugin>(rz_asm_get_plugins(core->rasm))
            .ForEach([&ret](const char * /*k*/, const RzAsmPlugin *ap) {
                ret << ap->name;
                return true;
            });
    return ret;
}

QStringList RizinWrapper::getAnalysisPluginNames()
{

    QStringList ret;
    CutterHtSP<RzAnalysisPlugin>(rz_analysis_get_plugins(core->analysis))
            .ForEach([&ret](const char * /*k*/, const RzAnalysisPlugin *ap) {
                ret << ap->name;
                return true;
            });
    return ret;
}

bool RizinWrapper::hasAssembler()
{

    QString archStr = this->getConfig("asm.arch");
    int currBits = this->getConfigi("asm.bits");
    if (!core->rasm || archStr.isEmpty() || currBits == 0) {
        return false;
    }

    bool found = false;
    CutterHtSP<RzAsmPlugin>(rz_asm_get_plugins(core->rasm))
            .ForEach([&](const char * /*k*/, const RzAsmPlugin *ap) {
                if (!ap->arch || !ap->assemble || !(ap->bits & currBits)) {
                    return true;
                }
                if (QString(ap->arch) == archStr) {
                    found = true;
                    return false;
                }
                return true;
            });
    return found;
}

QList<RzBinPluginDescription> RizinWrapper::getBinPluginDescriptions(bool bin, bool xtr)
{

    QList<RzBinPluginDescription> ret;
    if (bin) {
        CutterHtSP<RzBinPlugin>(core->bin->plugins)
                .ForEach([&ret](const char * /*k*/, const RzBinPlugin *bp) {
                    RzBinPluginDescription desc;
                    desc.name = bp->name ? bp->name : "";
                    desc.description = bp->desc ? bp->desc : "";
                    desc.license = bp->license ? bp->license : "";
                    desc.type = "bin";
                    ret.append(desc);
                    return true;
                });
    }
    if (xtr) {
        CutterHtSP<RzBinXtrPlugin>(core->bin->binxtrs)
                .ForEach([&ret](const char * /*k*/, const RzBinXtrPlugin *bx) {
                    RzBinPluginDescription desc;
                    desc.name = bx->name ? bx->name : "";
                    desc.description = bx->desc ? bx->desc : "";
                    desc.license = bx->license ? bx->license : "";
                    desc.type = "xtr";
                    ret.append(desc);
                    return true;
                });
    }
    return ret;
}

QList<RzIOPluginDescription> RizinWrapper::getRIOPluginDescriptions()
{

    QList<RzIOPluginDescription> ret;
    CutterHtSP<RzIOPlugin>(core->io->plugins)
            .ForEach([&ret](const char * /*k*/, const RzIOPlugin *p) {
                RzIOPluginDescription desc;
                desc.name = p->name ? p->name : "";
                desc.description = p->desc ? p->desc : "";
                desc.license = p->license ? p->license : "";
                desc.permissions = QString("r") + (p->write ? "w" : "_") + (p->isdbg ? "d" : "_");
                if (p->uris) {
                    desc.uris = QString::fromUtf8(p->uris).split(",");
                }
                ret.append(desc);
                return true;
            });
    return ret;
}

QList<RzCorePluginDescription> RizinWrapper::getRCorePluginDescriptions()
{

    QList<RzCorePluginDescription> ret;
    CutterHtSP<RzCorePlugin>(core->plugins)
            .ForEach([&ret](const char * /*k*/, const RzCorePlugin *p) {
                RzCorePluginDescription desc;
                desc.name = p->name ? p->name : "";
                desc.description = p->desc ? p->desc : "";
                desc.license = p->license ? p->license : "";
                ret.append(desc);
                return true;
            });
    return ret;
}

QList<RzAsmPluginDescription> RizinWrapper::getRAsmPluginDescriptions()
{

    QList<RzAsmPluginDescription> ret;
    CutterHtSP<RzAsmPlugin>(rz_asm_get_plugins(core->rasm))
            .ForEach([&ret, this](const char * /*k*/, const RzAsmPlugin *ap) {
                RzAsmPluginDescription plugin;

                plugin.name = ap->name;
                plugin.architecture = ap->arch;
                plugin.author = ap->author;
                plugin.version = ap->version;
                plugin.cpus = ap->cpus;
                plugin.description = ap->desc;
                plugin.license = ap->license;

                // Bits
                QStringList bitsList;
                if (ap->bits == 27) {
                    bitsList << "27";
                } else if (ap->bits == 0) {
                    bitsList << "any";
                } else {
                    for (int bits = 4; bits <= 64; bits *= 2) {
                        if (ap->bits & bits) {
                            bitsList << QString::number(bits);
                        }
                    }
                }
                plugin.bits = bitsList.join(" ");

                // Capabilities
                QString caps;
                caps += ap->assemble ? "a" : "_";
                caps += ap->disassemble ? "d" : "_";

                bool foundAnalysis = false;
                auto analysisPlugin =
                        CutterHtSP<RzAnalysisPlugin>(rz_analysis_get_plugins(core->analysis))
                                .Find(ap->name, &foundAnalysis);
                if (foundAnalysis && analysisPlugin) {
                    caps += "A";
                    caps += analysisPlugin->esil ? "e" : "_";
                    caps += analysisPlugin->il_config ? "I" : "_";
                } else {
                    caps += "__";
                }
                plugin.capabilities = caps;

                ret << plugin;
                return true;
            });

    return ret;
}

QList<FunctionDescription> RizinWrapper::getAllFunctions()
{

    const RzList *fcns = rz_analysis_function_list(core->analysis);
    QList<FunctionDescription> funcList;
    funcList.reserve(rz_list_length(fcns));

    RzListIter *iter;
    RzAnalysisFunction *fcn;
    CutterRzListForeach (fcns, iter, RzAnalysisFunction, fcn) {
        FunctionDescription function;
        function.offset = fcn->addr;
        function.linearSize = rz_analysis_function_linear_size(fcn);
        function.nargs = rz_analysis_arg_count(fcn);
        function.nlocals = rz_analysis_var_local_count(fcn);
        function.nbbs = rz_pvector_len(fcn->bbs);
        function.calltype = fcn->cc ? QString::fromUtf8(fcn->cc) : QString();
        function.name = fcn->name ? QString::fromUtf8(fcn->name) : QString();
        function.edges = rz_analysis_function_count_edges(fcn, nullptr);
        function.stackframe = fcn->maxstack;
        funcList.append(function);
    }

    return funcList;
}

static inline uint64_t rva(RzBinObject *o, uint64_t paddr, uint64_t vaddr, int va)
{
    return va ? rz_bin_object_get_vaddr(o, paddr, vaddr) : paddr;
}

QList<ImportDescription> RizinWrapper::getAllImports()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    const RzPVector *imports = rz_bin_object_get_imports(bf->o);
    if (!imports) {
        return {};
    }

    QList<ImportDescription> qList;
    const bool va = core->io->va || core->bin->is_debugger;
    for (const auto &import : CutterPVector<RzBinImport>(imports)) {
        if (RZ_STR_ISEMPTY(import->name)) {
            continue;
        }

        ImportDescription importDescription;

        const RzBinSymbol *sym = rz_bin_object_get_symbol_of_import(bf->o, import);
        const ut64 addr = sym ? rva(bf->o, sym->paddr, sym->vaddr, va) : UT64_MAX;
        QString name { import->name };
        if (RZ_STR_ISNOTEMPTY(import->classname)) {
            name = QString("%1.%2").arg(import->classname, import->name);
        }
        if (core->bin->prefix) {
            name = QString("%1.%2").arg(core->bin->prefix, name);
        }

        importDescription.ordinal = (int)import->ordinal;
        importDescription.bind = import->bind;
        importDescription.type = import->type;
        importDescription.libname = import->libname;
        importDescription.name = name;
        importDescription.plt = addr;

        qList << importDescription;
    }

    return qList;
}

QList<ExportDescription> RizinWrapper::getAllExports()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }

    const RzPVector *symbols = rz_bin_object_get_symbols(bf->o);
    if (!symbols) {
        return {};
    }

    const bool va = core->io->va || core->bin->is_debugger;
    const bool demangle = rz_config_get_b(core->config, "bin.demangle");

    QList<ExportDescription> ret;
    for (const auto &symbol : CutterPVector<RzBinSymbol>(symbols)) {
        if (!(symbol->name && rz_core_sym_is_export(symbol))) {
            continue;
        }

        RzBinSymNames sn = {};
        rz_core_sym_name_init(&sn, symbol, demangle);

        ExportDescription exportDescription;
        exportDescription.vaddr = rva(bf->o, symbol->paddr, symbol->vaddr, va);
        exportDescription.paddr = symbol->paddr;
        exportDescription.size = symbol->size;
        exportDescription.type = symbol->type;
        exportDescription.name = sn.symbolname;
        exportDescription.flagName = sn.nameflag;
        ret << exportDescription;

        rz_core_sym_name_fini(&sn);
    }
    return ret;
}

QList<SymbolDescription> RizinWrapper::getAllSymbols()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }

    QList<SymbolDescription> ret;
    const RzPVector *symbols = rz_bin_object_get_symbols(bf->o);
    if (symbols) {
        for (const auto &bs : CutterPVector<RzBinSymbol>(symbols)) {
            const QString type = QString(bs->bind) + " " + QString(bs->type);
            SymbolDescription symbol;
            symbol.vaddr = bs->vaddr;
            symbol.name = QString(bs->name);
            symbol.bind = QString(bs->bind);
            symbol.type = QString(bs->type);
            ret << symbol;
        }
    }

    const RzPVector *entries = rz_bin_object_get_entries(bf->o);
    if (symbols) {
        /* list entrypoints as symbols too */
        int n = 0;
        for (const auto &entry : CutterPVector<RzBinAddr>(entries)) {
            SymbolDescription symbol;
            symbol.vaddr = entry->vaddr;
            symbol.name = QString("entry") + QString::number(n++);
            symbol.bind.clear();
            symbol.type = "entry";
            ret << symbol;
        }
    }

    return ret;
}

QList<HeaderDescription> RizinWrapper::getAllHeaders()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    const RzPVector *fields = rz_bin_object_get_fields(bf->o);
    if (!fields) {
        return {};
    }
    QList<HeaderDescription> ret;
    for (auto field : CutterPVector<RzBinField>(fields)) {
        HeaderDescription header;
        header.vaddr = field->vaddr;
        header.paddr = field->paddr;
        header.value = RZ_STR_ISEMPTY(field->comment) ? "" : field->comment;
        header.name = field->name;
        ret << header;
    }
    return ret;
}

QList<FlirtDescription> RizinWrapper::getSignaturesDB()
{

    void *ptr = nullptr;
    const RzListIter *iter = nullptr;
    QList<FlirtDescription> sigdb;

    RzList *list = rz_core_analysis_sigdb_list(core, true);

    rz_list_foreach(list, iter, ptr)
    {
        const auto *sig = static_cast<RzSigDBEntry *>(ptr);
        FlirtDescription flirt;
        flirt.binName = sig->bin_name;
        flirt.archName = sig->arch_name;
        flirt.baseName = sig->base_name;
        flirt.shortPath = sig->short_path;
        flirt.filePath = sig->file_path;
        flirt.details = sig->details;
        flirt.nModules = QString::number(sig->n_modules);
        flirt.archBits = QString::number(sig->arch_bits);
        sigdb << flirt;
    }
    rz_list_free(list);

    return sigdb;
}

QList<CommentDescription> RizinWrapper::getAllComments(const QString &filterType)
{

    QList<CommentDescription> qList;
    RzIntervalTreeIter it;
    void *pVoid;
    RzAnalysisMetaItem *item;
    const RzSpace *spaces = rz_spaces_current(rz_analysis_get_meta_spaces(core->analysis));
    const RzIntervalTree *tmeta = rz_analysis_get_meta(core->analysis);
    RzStrEscOptions opt = {};
    opt.show_asciidot = false;
    opt.esc_bslash = true;
    opt.keep_printable = true;
    rz_interval_tree_foreach(tmeta, it, pVoid)
    {
        item = reinterpret_cast<RzAnalysisMetaItem *>(pVoid);
        if (item->type != RZ_META_TYPE_COMMENT) {
            continue;
        }
        if (spaces && spaces != item->space) {
            continue;
        }
        if (filterType != rz_meta_type_to_string(item->type)) {
            continue;
        }

        const RzIntervalNode *node = rz_interval_tree_iter_get(&it);
        CommentDescription comment;
        comment.offset = node->start;
        comment.name = fromOwnedCharPtr(rz_str_escape_utf8(item->str, &opt));
        qList << comment;
    }
    return qList;
}

QList<RelocDescription> RizinWrapper::getAllRelocs()
{

    QList<RelocDescription> ret;

    if (core && core->bin && core->bin->cur && core->bin->cur->o) {
        auto relocs = rz_bin_object_patch_relocs(core->bin->cur, core->bin->cur->o);
        if (!relocs) {
            return ret;
        }
        for (size_t i = 0; i < relocs->relocs_count; i++) {
            const RzBinReloc *reloc = relocs->relocs[i];
            RelocDescription desc;
            desc.vaddr = reloc->vaddr;
            desc.paddr = reloc->paddr;
            desc.type = (reloc->additive ? "ADD_" : "SET_") + QString::number(reloc->type);

            if (reloc->import) {
                desc.name = reloc->import->name;
            } else {
                desc.name = QString("reloc_%1").arg(QString::number(reloc->vaddr, 16));
            }

            ret << desc;
        }
    }

    return ret;
}

QList<StringDescription> RizinWrapper::getAllStrings(bool raw)
{

    RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    RzBinObject *obj = rz_bin_cur_object(core->bin);
    if (!obj) {
        return {};
    }

    const RzPVector *strings = nullptr;
    if (raw) {
        strings = rz_core_bin_whole_strings(core, bf);
    } else if (auto *bf = rz_bin_cur(core->bin)) {
        strings = rz_bin_object_get_strings(bf->o);
    }

    if (!strings) {
        return {};
    }

    const int va = core->io->va || core->bin->is_debugger;
    RzStrEscOptions opt = {};
    opt.show_asciidot = false;
    opt.esc_bslash = true;
    opt.esc_double_quotes = true;
    opt.keep_printable = true;

    QList<StringDescription> ret;
    for (const auto &str : CutterPVector<RzBinString>(strings)) {
        auto section = obj ? rz_bin_get_section_at(obj, str->paddr, 0) : nullptr;

        StringDescription string;
        string.string = rz_str_escape_utf8(str->string, &opt);
        string.vaddr = obj ? rva(obj, str->paddr, str->vaddr, va) : str->paddr;
        string.type = rz_str_enc_as_string(str->type);
        string.size = str->size;
        string.length = str->length;
        string.section = section ? section->name : "";

        ret << string;
    }

    return ret;
}

QList<FlagspaceDescription> RizinWrapper::getAllFlagspaces()
{

    QList<FlagspaceDescription> flagspaces;
    RzSpaceIter it;
    RzSpace *space;
    rz_flag_space_foreach(core->flags, it, space) // NOLINT
    {
        FlagspaceDescription flagspace;
        flagspace.name = space->name;
        flagspaces << flagspace;
    }
    return flagspaces;
}

QList<FlagDescription> RizinWrapper::getAllFlags(const QString &flagspace)
{

    QList<FlagDescription> flags;
    const std::string name =
            flagspace.isEmpty() || flagspace.isNull() ? "*" : flagspace.toStdString();
    const RzSpace *space = rz_flag_space_get(core->flags, name.c_str());
    rz_flag_foreach_space(
            core->flags, space,
            [](RzFlagItem *item, void *user) {
                FlagDescription flag;
                flag.offset = item->offset;
                flag.size = item->size;
                flag.name = item->name;
                flag.realname = item->name;
                reinterpret_cast<QList<FlagDescription> *>(user)->append(flag);
                return true;
            },
            &flags);
    return flags;
}

SectionDescription RizinWrapper::getSectionAtAddress(RVA addr)
{
    RzBinObject *o = rz_bin_cur_object(core->bin);
    if (!o) {
        return {};
    }
    const RzBinSection *section = rz_bin_get_section_at(o, addr, true);
    if (!section) {
        return {};
    }
    RzList *hashnames = rz_list_newf(free);
    if (!hashnames) {
        return {};
    }
    SectionDescription desc;
    desc.vaddr = section->vaddr;
    desc.paddr = section->paddr;
    desc.size = section->size;
    desc.name = section->name;
    desc.vsize = section->vsize;
    desc.perm = rz_str_rwx_i(section->perm);
    if (desc.size > 0) {
        HtSS *digests = rz_core_bin_create_digests(core, desc.paddr, desc.size, hashnames);
        if (!digests) {
            return {};
        }

        const char *entropy = (const char *)ht_ss_find(digests, "entropy", nullptr);
        desc.entropy = rz_str_get(entropy);
        ht_ss_free(digests);
    }

    return desc;
}

QList<SectionDescription> RizinWrapper::getAllSections()
{

    QList<SectionDescription> sections;

    RzBinObject *o = rz_bin_cur_object(core->bin);
    if (!o) {
        return sections;
    }

    RzPVector *sects = rz_bin_object_get_sections(o);
    if (!sects) {
        return sections;
    }
    RzList *hashnames = rz_list_newf(free);
    if (!hashnames) {
        return sections;
    }
    rz_list_push(hashnames, rz_str_dup("entropy"));
    for (const auto &sect : CutterPVector<RzBinSection>(sects)) {
        if (RZ_STR_ISEMPTY(sect->name)) {
            continue;
        }

        SectionDescription section;
        section.name = sect->name;
        section.vaddr = sect->vaddr;
        section.vsize = sect->vsize;
        section.paddr = sect->paddr;
        section.size = sect->size;
        section.perm = rz_str_rwx_i(sect->perm);
        if (sect->size > 0) {
            HtSS *digests = rz_core_bin_create_digests(core, sect->paddr, sect->size, hashnames);
            if (!digests) {
                continue;
            }
            const char *entropy = (const char *)ht_ss_find(digests, "entropy", nullptr);
            section.entropy = rz_str_get(entropy);
            ht_ss_free(digests);
        }

        sections << section;
    }
    rz_pvector_free(sects);
    return sections;
}

QStringList RizinWrapper::getSectionList()
{

    QStringList ret;

    RzBinObject *o = rz_bin_cur_object(core->bin);
    if (!o) {
        return ret;
    }

    RzPVector *sects = rz_bin_object_get_sections(o);
    if (!sects) {
        return ret;
    }
    for (const auto &sect : CutterPVector<RzBinSection>(sects)) {
        ret << sect->name;
    }
    rz_pvector_free(sects);
    return ret;
}

static inline QString permsStr(int perms)
{
    return QString((perms & RZ_PERM_SHAR) ? 's' : '-') + rz_str_rwx_i(perms);
}

QList<SegmentDescription> RizinWrapper::getAllSegments()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    RzPVector *segments = rz_bin_object_get_segments(bf->o);
    if (!segments) {
        return {};
    }

    QList<SegmentDescription> ret;
    for (const auto &segment : CutterPVector<RzBinSection>(segments)) {
        SegmentDescription segDesc;
        segDesc.name = segment->name;
        segDesc.vaddr = segment->vaddr;
        segDesc.paddr = segment->paddr;
        segDesc.size = segment->size;
        segDesc.vsize = segment->vsize;
        segDesc.perm = permsStr(segment->perm);
        ret << segDesc;
    }
    rz_pvector_free(segments);

    return ret;
}

QList<EntrypointDescription> RizinWrapper::getAllEntrypoint()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    const bool va = core->io->va || core->bin->is_debugger;
    const ut64 baddr = rz_bin_get_baddr(core->bin);
    const ut64 laddr = rz_bin_get_laddr(core->bin);

    QList<EntrypointDescription> qList;
    const RzPVector *entries = rz_bin_object_get_entries(bf->o);
    for (const auto &entry : CutterPVector<RzBinAddr>(entries)) {
        if (entry->type != RZ_BIN_ENTRY_TYPE_PROGRAM) {
            continue;
        }
        const char *type = rz_bin_entry_type_string(entry->type);

        EntrypointDescription entrypointDescription;
        entrypointDescription.vaddr = rva(bf->o, entry->paddr, entry->vaddr, va);
        entrypointDescription.paddr = entry->paddr;
        entrypointDescription.baddr = baddr;
        entrypointDescription.laddr = laddr;
        entrypointDescription.haddr = entry->hpaddr ? entry->hpaddr : UT64_MAX;
        entrypointDescription.type = type ? type : "unknown";
        qList << entrypointDescription;
    }

    return qList;
}

QList<BinClassDescription> RizinWrapper::getAllClassesFromBin()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }

    const RzPVector *cs = rz_bin_object_get_classes(bf->o);
    if (!cs) {
        return {};
    }

    QList<BinClassDescription> qList;
    RzListIter *iter2, *iter3;
    RzBinSymbol *sym;
    RzBinClassField *f;
    for (const auto &c : CutterPVector<RzBinClass>(cs)) {
        BinClassDescription classDescription;
        classDescription.name = c->name;
        classDescription.addr = c->addr;
        CutterRzListForeach (c->methods, iter2, RzBinSymbol, sym) {
            BinClassMethodDescription methodDescription;
            methodDescription.name = sym->name;
            methodDescription.addr = sym->vaddr;
            classDescription.methods << methodDescription;
        }
        CutterRzListForeach (c->fields, iter3, RzBinClassField, f) {
            BinClassFieldDescription fieldDescription;
            fieldDescription.name = f->name;
            fieldDescription.addr = f->vaddr;
            classDescription.fields << fieldDescription;
        }
        qList << classDescription;
    }
    return qList;
}

QList<BinClassDescription> RizinWrapper::getAllClassesFromFlags()
{
    static const QRegularExpression classFlagRegExp("^class\\.(.*)$");
    static const QRegularExpression methodFlagRegExp("^method\\.([^\\.]*)\\.(.*)$");

    QList<BinClassDescription> ret;
    QMap<QString, BinClassDescription *> classesCache;

    for (const auto &item : getAllFlags("classes")) {
        QRegularExpressionMatch match = classFlagRegExp.match(item.name);
        if (match.hasMatch()) {
            const QString className = match.captured(1);
            BinClassDescription *desc = nullptr;
            auto it = classesCache.find(className);
            if (it == classesCache.end()) {
                const BinClassDescription cls = {};
                ret << cls;
                desc = &ret.last();
                classesCache[className] = desc;
            } else {
                desc = it.value();
            }
            desc->name = match.captured(1);
            desc->addr = item.offset;
            continue;
        }

        match = methodFlagRegExp.match(item.name);
        if (match.hasMatch()) {
            const QString className = match.captured(1);
            BinClassDescription *classDesc = nullptr;
            auto it = classesCache.find(className);
            if (it == classesCache.end()) {
                // add a new stub class, will be replaced if class flag comes after it
                BinClassDescription cls;
                cls.name = tr("Unknown (%1)").arg(className);
                cls.addr = RVA_INVALID;
                ret << cls;
                classDesc = &ret.last();
                classesCache[className] = classDesc;
            } else {
                classDesc = it.value();
            }

            BinClassMethodDescription meth;
            meth.name = match.captured(2);
            meth.addr = item.offset;
            classDesc->methods << meth;
            continue;
        }
    }
    return ret;
}

QList<QString> RizinWrapper::getAllAnalysisClasses(bool sorted)
{

    QList<QString> ret;
    const PVectorPtr l = makePVectorPtr(rz_analysis_class_get_all(core->analysis, sorted));
    if (!l) {
        return ret;
    }
    ret.reserve(static_cast<int>(rz_pvector_len(l.get())));
    for (const auto &kv : CutterPVector<SdbKv>(l.get())) {
        ret.append(QString::fromUtf8(reinterpret_cast<const char *>(kv->base.key)));
    }
    return ret;
}

QList<AnalysisMethodDescription> RizinWrapper::getAnalysisClassMethods(const QString &cls)
{

    QList<AnalysisMethodDescription> ret;

    RzVector *meths = rz_analysis_class_method_get_all(core->analysis, cls.toUtf8().constData());
    if (!meths) {
        return ret;
    }

    ret.reserve(static_cast<int>(meths->len));
    RzAnalysisMethod *meth;
    CutterRzVectorForeach(meths, meth, RzAnalysisMethod)
    {
        AnalysisMethodDescription desc;
        desc.name = QString::fromUtf8(meth->name);
        desc.realName = QString::fromUtf8(meth->real_name);
        desc.addr = meth->addr;
        desc.vtableOffset = meth->vtable_offset;
        ret.append(desc);
    }
    rz_vector_free(meths);

    return ret;
}

QList<AnalysisBaseClassDescription> RizinWrapper::getAnalysisClassBaseClasses(const QString &cls)
{

    QList<AnalysisBaseClassDescription> ret;

    RzVector *bases = rz_analysis_class_base_get_all(core->analysis, cls.toUtf8().constData());
    if (!bases) {
        return ret;
    }

    ret.reserve(static_cast<int>(bases->len));
    RzAnalysisBaseClass *base;
    CutterRzVectorForeach(bases, base, RzAnalysisBaseClass)
    {
        AnalysisBaseClassDescription desc;
        desc.id = QString::fromUtf8(base->id);
        desc.offset = base->offset;
        desc.className = QString::fromUtf8(base->class_name);
        ret.append(desc);
    }
    rz_vector_free(bases);

    return ret;
}

QList<AnalysisVTableDescription> RizinWrapper::getAnalysisClassVTables(const QString &cls)
{

    QList<AnalysisVTableDescription> acVtables;

    RzVector *vtables = rz_analysis_class_vtable_get_all(core->analysis, cls.toUtf8().constData());
    if (!vtables) {
        return acVtables;
    }

    acVtables.reserve(static_cast<int>(vtables->len));
    RzAnalysisVTable *vtable;
    CutterRzVectorForeach(vtables, vtable, RzAnalysisVTable)
    {
        AnalysisVTableDescription desc;
        desc.id = QString::fromUtf8(vtable->id);
        desc.offset = vtable->offset;
        desc.addr = vtable->addr;
        acVtables.append(desc);
    }
    rz_vector_free(vtables);

    return acVtables;
}

void RizinWrapper::createNewClass(const QString &cls)
{

    rz_analysis_class_create(core->analysis, cls.toUtf8().constData());
}

void RizinWrapper::renameClass(const QString &oldName, const QString &newName)
{

    rz_analysis_class_rename(core->analysis, oldName.toUtf8().constData(),
                             newName.toUtf8().constData());
}

void RizinWrapper::deleteClass(const QString &cls)
{

    rz_analysis_class_delete(core->analysis, cls.toUtf8().constData());
}

bool RizinWrapper::getAnalysisMethod(const QString &cls, const QString &meth,
                                     AnalysisMethodDescription *desc)
{

    RzAnalysisMethod analysisMeth;
    if (rz_analysis_class_method_get(core->analysis, cls.toUtf8().constData(),
                                     meth.toUtf8().constData(), &analysisMeth)
        != RZ_ANALYSIS_CLASS_ERR_SUCCESS) {
        return false;
    }
    desc->name = QString::fromUtf8(analysisMeth.name);
    desc->realName = QString::fromUtf8(analysisMeth.real_name);
    desc->addr = analysisMeth.addr;
    desc->vtableOffset = analysisMeth.vtable_offset;
    rz_analysis_class_method_fini(&analysisMeth);
    return true;
}

void RizinWrapper::setAnalysisMethod(const QString &className,
                                     const AnalysisMethodDescription &meth)
{

    RzAnalysisMethod analysisMeth;
    analysisMeth.name = rz_str_dup(meth.name.toUtf8().constData());
    analysisMeth.real_name = rz_str_dup(meth.realName.toUtf8().constData());
    analysisMeth.addr = meth.addr;
    analysisMeth.vtable_offset = meth.vtableOffset;
    rz_analysis_class_method_set(core->analysis, className.toUtf8().constData(), &analysisMeth);
    rz_analysis_class_method_fini(&analysisMeth);
}

void RizinWrapper::renameAnalysisMethod(const QString &className, const QString &oldMethodName,
                                        const QString &newMethodName)
{

    rz_analysis_class_method_rename(core->analysis, className.toUtf8().constData(),
                                    oldMethodName.toUtf8().constData(),
                                    newMethodName.toUtf8().constData());
}

void RizinWrapper::deleteAnalysisMethod(const QString &className, const QString &methodName)
{
    rz_analysis_class_method_delete(core->analysis, className.toUtf8().constData(),
                                    methodName.toUtf8().constData());
}

QList<ResourcesDescription> RizinWrapper::getAllResources()
{

    const RzBinFile *bf = rz_bin_cur(core->bin);
    if (!bf) {
        return {};
    }
    const RzPVector *resources = rz_bin_object_get_resources(bf->o);
    if (!resources) {
        return {};
    }

    QList<ResourcesDescription> resourcesDescriptions;

    for (const auto &resource : CutterPVector<RzBinResource>(resources)) {
        ResourcesDescription description;
        description.name = resource->name;
        description.vaddr = resource->vaddr;
        description.index = resource->index;
        description.type = resource->type;
        description.size = resource->size;
        description.lang = resource->language;

        resourcesDescriptions << description;
    }

    return resourcesDescriptions;
}

QList<VTableDescription> RizinWrapper::getAllVTables()
{

    QList<VTableDescription> vtableDescs;
    RVTableContext context;
    rz_analysis_vtable_begin(core->analysis, &context);
    RzList *vtables = rz_analysis_vtable_search(&context);
    RzListIter *iter;
    RVTableInfo *table;
    RVTableMethodInfo *method;
    CutterRzListForeach (vtables, iter, RVTableInfo, table) {
        VTableDescription tableDesc;
        tableDesc.addr = table->saddr;
        CutterRzVectorForeach(&table->methods, method, RVTableMethodInfo)
        {
            BinClassMethodDescription methodDesc;
            const RzAnalysisFunction *fcn = rz_analysis_get_fcn_in(core->analysis, method->addr, 0);
            const char *fname = fcn ? fcn->name : nullptr;
            methodDesc.addr = method->addr;
            methodDesc.name = fname;
            tableDesc.methods << methodDesc;
        }
        vtableDescs << tableDesc;
    }
    rz_list_free(vtables);
    return vtableDescs;
}

QList<BacktraceDescription> RizinWrapper::getAllBacktraces()
{
    QList<BacktraceDescription> backtraces;

    RzList *list = rz_core_debug_backtraces(core);
    RzListIter *iter;
    RzBacktrace *bt;
    CutterRzListForeach (list, iter, RzBacktrace, bt) {
        BacktraceDescription backtrace;
        backtrace.functionName = bt->fcn ? bt->fcn->name : "";
        backtrace.pc = bt->frame ? bt->frame->addr : 0;
        backtrace.sp = bt->frame ? bt->frame->sp : 0;
        backtrace.frameSize = QString::number(bt->frame ? bt->frame->size : 0);
        backtrace.description = bt->desc;
        backtraces.append(backtrace);
    }
    rz_list_free(list);
    return backtraces;
}

QList<EvaluableVarDescription> RizinWrapper::getAllEvaluableVars()
{
    auto rzConfigIteratorCb = [](const RzConfigEntry *entry, void *user) -> bool {
        if (!entry) {
            return true;
        }

        auto *evalVarsList = static_cast<QList<EvaluableVarDescription> *>(user);
        EvaluableVarDescription var;

        var.name = QString::fromUtf8(rz_config_entry_get_name(entry));
        var.description = QString::fromUtf8(rz_config_entry_get_desc(entry));
        QVariant value;

        if (entry->is_variable) {
            const RzConfigVar *v = &entry->var;
            var.readOnly = rz_config_var_is_readonly(v);

            const ut32 flags = rz_config_var_get_flags(v);
            if (RZ_CONFIG_VAR_IS_TYPE(flags, RZ_CONFIG_VAR_TYPE_BOOL)) {
                var.type = EvaluableVarDescription::Bool;
            } else if (RZ_CONFIG_VAR_IS_TYPE(flags, RZ_CONFIG_VAR_TYPE_STR)) {
                var.type = EvaluableVarDescription::String;
            } else if (RZ_CONFIG_VAR_IS_TYPE(flags, RZ_CONFIG_VAR_TYPE_INT)) {
                var.type = EvaluableVarDescription::Int;
            } else if (RZ_CONFIG_VAR_IS_TYPE(flags, RZ_CONFIG_VAR_TYPE_ITV)) {
                var.type = EvaluableVarDescription::Interval;
                const RzInterval itv = rz_config_var_get_interval(v);
                value = QVariant::fromValue(itv);
            } else if (RZ_CONFIG_VAR_IS_TYPE(flags, RZ_CONFIG_VAR_TYPE_SET)) {
                var.type = EvaluableVarDescription::Set;
                RzSetS *set = rz_config_var_get_set(v);
                value = QVariant::fromValue(convertRzSetS(set));
                rz_set_s_free(set);
            }

            if (value.isNull()) {
                value = QString::fromUtf8(rz_config_entry_get_as_string(entry));
            }
            var.value = value;

            const RzSetS *optionsSet = rz_config_var_get_options(v);
            if (optionsSet) {
                var.options = convertRzSetS(optionsSet);
            }
        } else {
            const RzConfigNode *node = &entry->node;
            var.readOnly = node->flags & CN_RO;
            if (node->flags & CN_BOOL) {
                var.type = EvaluableVarDescription::Bool;
            } else if (node->flags & CN_STR) {
                var.type = EvaluableVarDescription::String;
            } else if (node->flags & CN_INT) {
                var.type = EvaluableVarDescription::Int;
            }

            var.value = QString::fromUtf8(rz_config_entry_get_as_string(entry));

            if (node->options) {
                var.options = convertRzSetS(node->options);
            }
        }

        evalVarsList->append(var);
        return true;
    };

    QList<EvaluableVarDescription> evalVars;

    CutterHtSP<RzConfig>(core->plugin_configs)
            .ForEach([&evalVars, rzConfigIteratorCb](const char *, const RzConfig *config) {
                if (config) {
                    rz_config_iterate_over(config, rzConfigIteratorCb, &evalVars);
                }
                return true;
            });

    if (core->config) {
        rz_config_iterate_over(core->config, rzConfigIteratorCb, &evalVars);
    }

    return evalVars;
}

QList<QString> RizinWrapper::getAllEvaluableVarSpaces()
{

    QList<QString> evalVarSpaces;

    RzList *spaces = rz_core_config_in_space(core, nullptr);
    RzListIter *iter;
    char *space;
    CutterRzListForeach (spaces, iter, char, space) {
        evalVarSpaces << QString::fromUtf8(space);
    }

    rz_list_free(spaces);

    return evalVarSpaces;
}

QList<TypeDescription> RizinWrapper::getAllTypes()
{
    QList<TypeDescription> types;

    types.append(getAllPrimitiveTypes());
    types.append(getAllUnions());
    types.append(getAllStructs());
    types.append(getAllEnums());
    types.append(getAllTypedefs());

    return types;
}

QList<TypeDescription> RizinWrapper::getBaseType(RzBaseTypeKind kind, const char *category)
{

    QList<TypeDescription> types;

    const RzTypeDB *typedb = rz_analysis_get_type_db(core->analysis);
    RzList *ts = rz_type_db_get_base_types_of_kind(typedb, kind);
    RzBaseType *type;
    RzListIter *iter;

    CutterRzListForeach (ts, iter, RzBaseType, type) {
        TypeDescription exp;

        exp.type = type->name;
        exp.size = rz_type_db_base_get_bitsize(typedb, type);
        exp.format = rz_base_type_as_format(typedb, type);
        exp.typeClass = rz_type_typeclass_as_string(rz_base_type_typeclass(typedb, type));
        exp.category = tr(category);
        types << exp;
    }
    rz_list_free(ts);

    return types;
}

QList<TypeDescription> RizinWrapper::getAllPrimitiveTypes()
{
    return getBaseType(RZ_BASE_TYPE_KIND_ATOMIC, "Primitive");
}

QList<TypeDescription> RizinWrapper::getAllUnions()
{
    return getBaseType(RZ_BASE_TYPE_KIND_UNION, "Union");
}

QList<TypeDescription> RizinWrapper::getAllStructs()
{
    return getBaseType(RZ_BASE_TYPE_KIND_STRUCT, "Struct");
}

QList<TypeDescription> RizinWrapper::getAllEnums()
{
    return getBaseType(RZ_BASE_TYPE_KIND_ENUM, "Enum");
}

QList<TypeDescription> RizinWrapper::getAllTypedefs()
{
    return getBaseType(RZ_BASE_TYPE_KIND_TYPEDEF, "Typedef");
}

QList<QString> RizinWrapper::getAllTypeClasses()
{
    QList<QString> typeClasses;

    // Starting loop from "NONE" instead of "Num" on purpose because typeclass for a type can be set
    // to "NONE" in types widget. If we started the loop from "Num" here, then there would be
    // no option to set typeclass to "NONE" through the context menu inside types widget
    for (RzTypeTypeclass tc = RZ_TYPE_TYPECLASS_NONE; tc < RZ_TYPE_TYPECLASS_INVALID;
         tc = static_cast<RzTypeTypeclass>(tc + 1)) {
        typeClasses << rz_type_typeclass_as_string(tc);
    }

    return typeClasses;
}

QString RizinWrapper::getTypeAsC(const QString &name)
{

    QString output = "Failed to fetch the output.";
    if (name.isEmpty()) {
        return output;
    }
    char *earg = rz_cmd_escape_arg(name.toUtf8().constData(), RZ_CMD_ESCAPE_ONE_ARG);
    QString result = fromOwnedCharPtr(rz_core_types_as_c(core, earg, true));
    free(earg);
    return result;
}

bool RizinWrapper::typeExists(const QString &typeName)
{

    return rz_type_exists(rz_analysis_get_type_db(core->analysis), typeName.toUtf8().constData());
}

bool RizinWrapper::isAddressMapped(RVA addr)
{

    return rz_io_map_get(core->io, addr);
}

QList<SearchDescription> RizinWrapper::getAllSearchCommand(const QString &searchFor,
                                                           SearchKind kind, const QString &in)
{

    QList<SearchDescription> searchRef;

    TempConfig cfg;
    cfg.set("search.in", in);
    CutterJson searchArray;
    const char *arg = rz_cmd_escape_arg(searchFor.toUtf8().constData(), RZ_CMD_ESCAPE_ONE_ARG);
    if (!arg) {
        return {};
    }

    QString cmd, suffix;
    // Those are the searches which don't follow the search hit standardization of the new
    // search yet.
    switch (kind) {
    default:
        qWarning() << tr("Error invalid search kind\n");
        return searchRef;
    case SearchKind::AsmCode:
        cmd = "/acj";
        break;
    case SearchKind::ROPGadgets:
        cmd = "/Rj";
        break;
    case SearchKind::ROPGadgetsRegex:
        cmd = "/R/j";
        break;
    }
    // Legacy commands don't get escaped arguments.
    auto cstr = QString("%1 %2").arg(cmd, kind == SearchKind::AsmCode ? searchFor : arg);
    searchArray = cmdj(cstr);
    if (kind == SearchKind::ROPGadgets || kind == SearchKind::ROPGadgetsRegex) {
        for (const auto &searchObject : searchArray) {
            SearchDescription exp;

            exp.code.clear();
            for (const auto &gadget : searchObject[RJsonKey::opcodes]) {
                exp.code += gadget[RJsonKey::opcode].toString() + ";  ";
            }

            exp.offset = searchObject[RJsonKey::opcodes].first()[RJsonKey::offset].toRVA();
            exp.size = searchObject[RJsonKey::size].toUt64();

            searchRef << exp;
        }
        return searchRef;
    }
    for (const auto &searchObject : searchArray) {
        SearchDescription exp;

        exp.offset = searchObject[RJsonKey::offset].toRVA();
        exp.size = searchObject[RJsonKey::len].toUt64();
        exp.code = searchObject[RJsonKey::code].toString();
        exp.data = searchObject[RJsonKey::data].toString();
        exp.detail = rz_meta_get_string(core->analysis, RZ_META_TYPE_COMMENT, exp.offset);

        searchRef << exp;
    }
    return searchRef;
}

static UniquePtrC<RzSearchOpt, &rz_search_opt_free> cutterSetupSearchOptions(RzCore *core)
{
    auto searchOpts = UniquePtrC<RzSearchOpt, &rz_search_opt_free>(rz_search_opt_new());
    if (!searchOpts) {
        return {};
    }
    auto maxThreads = (RzThreadNCores)rz_config_get_i(core->config, "search.max_threads");
    maxThreads = rz_th_max_threads(maxThreads);
    const ut32 maxHits = rz_config_get_i(core->config, "search.maxhits");
    const char *showProgress = rz_config_get(core->config, "search.show_progress");
    if (!(rz_search_opt_set_max_threads(searchOpts.get(), maxThreads)
          && rz_search_opt_set_max_hits(searchOpts.get(), maxHits)
          && rz_search_opt_set_show_progress_from_str(searchOpts.get(), showProgress))) {
        RZ_LOG_ERROR("Failed setup find options.\n");
        return {};
    }

    RzSearchFindOpt *fopts = rz_core_setup_default_search_find_opts(core);
    if (!fopts) {
        RZ_LOG_ERROR("Failed init find options.\n");
        return {};
    }
    if (!rz_search_opt_set_find_options(searchOpts.get(), fopts)) {
        RZ_LOG_ERROR("Failed add find options to the search options.\n");
        return {};
    }
    return searchOpts;
}

class CutterSearchLock
{
public:
    CutterSearchLock(RzCore *core) : core(core)
    {
        rz_interrupt_break_push(core->intr, nullptr, nullptr);
        core->in_search = true;
    }
    ~CutterSearchLock()
    {
        rz_interrupt_break_pop(core->intr);
        core->in_search = false;
    }

private:
    RzCore *core = nullptr;
};

static QString cutterGetSearchHitData(RzCore *core, SearchKind kind, RzSearchHit *hit)
{
    QString data = "";
    const size_t dataSize = RZ_MAX(hit->size, 16);
    std::vector<ut8> buffer(dataSize);

    if (!rz_io_read_at_mapped(core->io, hit->address, buffer.data(), dataSize)) {
        return "";
    }

    switch (kind) {
    default:
        // for some kinds, we don't do anything.
        break;
    case SearchKind::Value32BE:
        /* fall-thru */
    case SearchKind::Value32LE:
        /* fall-thru */
    case SearchKind::Value64BE:
        /* fall-thru */
    case SearchKind::Value64LE:
        /* fall-thru */
    case SearchKind::HexString:
        /* fall-thru */
    case SearchKind::CryptographicMaterial:
        /* fall-thru */
    case SearchKind::MagicSignature: {
        data = fromOwnedCharPtr(rz_hex_bin2strdup(buffer.data(), dataSize));
        break;
    }
    case SearchKind::String:
        /* fall-thru */
    case SearchKind::StringCaseInsensitive:
        /* fall-thru */
    case SearchKind::StringRegexExtended: {
        RzStrStringifyOpt sopt;
        RzStrEnc encoding = RZ_STRING_ENC_GUESS;
        QString enc = hit->hit_desc;
        enc = enc.section(".", 1, 1);
        if (!enc.isEmpty()) {
            encoding = rz_str_enc_string_as_type(enc.toUtf8().constData());
        }

        if (encoding == RZ_STRING_ENC_GUESS) {
            encoding = rz_str_guess_encoding_from_buffer(buffer.data(), dataSize);
        }

        sopt.buffer = buffer.data();
        sopt.length = dataSize;
        sopt.encoding = encoding;
        sopt.wrap_at = 0;
        sopt.escape_nl = false;
        sopt.json = false;
        sopt.stop_at_nil = true;
        sopt.stop_at_unprintable = false;
        sopt.urlencode = false;

        data = fromOwnedCharPtr(rz_str_stringify_raw_buffer(&sopt, nullptr));
        break;
    }
    }

    return data;
}

static QString cutterValueAsHex(const QString &strVal, bool bigEndian, size_t size)
{
    const ut64 value = rz_num_math(nullptr, strVal.toUtf8().constData());
    ut8 buffer[sizeof(ut64)] = { 0 };
    char output[64] = { 0 };
    rz_write_ble(buffer, value, bigEndian, size);
    rz_hex_bin2str(buffer, size == 32 ? 4 : 8, output);
    return output;
}

QList<SearchDescription> RizinWrapper::getAllSearch(QString searchFor, SearchKind kind,
                                                    const QString &in)
{
    if (searchFor.isEmpty() && kind != SearchKind::CryptographicMaterial
        && kind != SearchKind::MagicSignature) {
        return {};
    }

    // call the oldsyle command for this search.
    // this must be done before CORE_LOCK() to avoid deadlocks.
    switch (kind) {
    case SearchKind::AsmCode:
        /* fall-thru */
    case SearchKind::ROPGadgets:
        /* fall-thru */
    case SearchKind::ROPGadgetsRegex:
        // old style search
        return getAllSearchCommand(searchFor, kind, in);
    default:
        // use C API
        break;
    }

    if (core->in_search) {
        // this is impossible to happen, unless the user runs
        // search via terminal before calling the Qt UI
        RZ_LOG_ERROR("cutter: recursive search detected, search aborted.\n");
        return {};
    }

    // this takes ownership of the search lock
    const CutterSearchLock searchLock(core);

    TempConfig cfg;
    cfg.set("search.in", in);

    QList<SearchDescription> searchRef;
    RzList /*<RzSearchHit *>*/ *hits = nullptr;
    auto userOpts = cutterSetupSearchOptions(core);
    if (!userOpts) {
        return searchRef;
    }

    switch (kind) {
    default:
        qWarning() << tr("Error invalid search kind\n");
        return searchRef;
    case SearchKind::HexString: {
        RzSearchBytesPattern *pattern =
                rz_search_parse_byte_pattern(searchFor.toUtf8().constData(), "bytes");
        if (!pattern) {
            return searchRef;
        }
        hits = rz_core_search_bytes(core, userOpts.get(), pattern);
        break;
    }
    case SearchKind::Value32BE: {
        searchFor = cutterValueAsHex(searchFor, true, 32);
        RzSearchBytesPattern *pattern =
                rz_search_parse_byte_pattern(searchFor.toUtf8().constData(), "value32.be");
        if (!pattern) {
            return searchRef;
        }
        hits = rz_core_search_bytes(core, userOpts.get(), pattern);
        break;
    }
    case SearchKind::Value32LE: {
        searchFor = cutterValueAsHex(searchFor, false, 32);
        RzSearchBytesPattern *pattern =
                rz_search_parse_byte_pattern(searchFor.toUtf8().constData(), "value32.le");
        if (!pattern) {
            return searchRef;
        }
        hits = rz_core_search_bytes(core, userOpts.get(), pattern);
        break;
    }
    case SearchKind::Value64BE: {
        searchFor = cutterValueAsHex(searchFor, true, 64);
        RzSearchBytesPattern *pattern =
                rz_search_parse_byte_pattern(searchFor.toUtf8().constData(), "value64.be");
        if (!pattern) {
            return searchRef;
        }
        hits = rz_core_search_bytes(core, userOpts.get(), pattern);
        break;
    }
    case SearchKind::Value64LE: {
        searchFor = cutterValueAsHex(searchFor, false, 64);
        RzSearchBytesPattern *pattern =
                rz_search_parse_byte_pattern(searchFor.toUtf8().constData(), "value64.le");
        if (!pattern) {
            return searchRef;
        }
        hits = rz_core_search_bytes(core, userOpts.get(), pattern);
        break;
    }
    case SearchKind::String:
    case SearchKind::StringCaseInsensitive: {
        const auto str = searchFor.toUtf8();
        hits = rz_core_search_string(core, userOpts.get(), str.constData(), str.size(),
                                     kind == SearchKind::StringCaseInsensitive
                                             ? RZ_REGEX_CASELESS | RZ_REGEX_LITERAL
                                             : RZ_REGEX_LITERAL,
                                     RZ_STRING_ENC_GUESS);
        break;
    }
    case SearchKind::StringRegexExtended:
        hits = rz_core_search_string(core, userOpts.get(), searchFor.toUtf8().constData(), 0,
                                     RZ_REGEX_EXTENDED, RZ_STRING_ENC_GUESS);
        break;
    case SearchKind::CryptographicMaterial:
        hits = rz_core_search_cryptographic_material(core, userOpts.get(),
                                                     RZ_SEARCH_COLLECTION_CRYPTOGRAPHIC_ALL);
        break;
    case SearchKind::MagicSignature:
        hits = rz_core_search_magic(core, userOpts.get(), nullptr);
        break;
    }

    RzListIter *it;
    RzSearchHit *hit;
    CutterRzListForeach (hits, it, RzSearchHit, hit) {
        SearchDescription exp;
        const QString detail = fromOwnedCharPtr(rz_search_hit_detail_as_string(hit));

        exp.offset = hit->address;
        exp.size = hit->size;
        exp.data = cutterGetSearchHitData(core, kind, hit).trimmed();
        exp.detail = hit->hit_desc;
        if (!detail.isEmpty()) {
            exp.detail += " (" + detail + ")";
        }
        exp.detail += " ";
        exp.detail += rz_meta_get_string(core->analysis, RZ_META_TYPE_COMMENT, exp.offset);
        exp.detail = exp.detail.trimmed();

        searchRef << exp;
    }

    rz_list_free(hits);
    return searchRef;
}

QList<XrefDescription> RizinWrapper::collectXRefsForVariable(const QString &variableName,
                                                             RVA offset, int accessTypeMask,
                                                             bool stopAtFirst)
{
    auto fcn = functionIn(offset);
    if (!fcn) {
        return {};
    }

    QList<XrefDescription> xrefs;
    for (const auto &v : CutterPVector<RzAnalysisVar>(&fcn->vars)) {
        if (variableName != v->name) {
            continue;
        }
        RzAnalysisVarAccess *acc;
        CutterRzVectorForeach(&v->accesses, acc, RzAnalysisVarAccess)
        {
            if (!(acc->type & accessTypeMask)) {
                continue;
            }
            XrefDescription xref;
            const RVA addr = fcn->addr + acc->offset;
            xref.from = addr;
            xref.to = addr;

            if (acc->type & RZ_ANALYSIS_VAR_ACCESS_TYPE_WRITE) {
                xref.fromStr = rzAddressString(addr);
            } else {
                xref.toStr = rzAddressString(addr);
            }

            xrefs << xref;
            if (stopAtFirst) {
                return xrefs;
            }
        }
    }
    return xrefs;
}

QList<XrefDescription> RizinWrapper::getXRefsForVariable(const QString &variableName,
                                                         bool findWrites, RVA offset)
{
    const ut8 mask =
            findWrites ? RZ_ANALYSIS_VAR_ACCESS_TYPE_WRITE : RZ_ANALYSIS_VAR_ACCESS_TYPE_READ;
    return collectXRefsForVariable(variableName, offset, mask, false);
}

XrefDescription RizinWrapper::getFirstXRefForVariable(const QString &variableName, RVA offset)
{
    const ut8 mask = RZ_ANALYSIS_VAR_ACCESS_TYPE_WRITE | RZ_ANALYSIS_VAR_ACCESS_TYPE_READ;
    auto result = collectXRefsForVariable(variableName, offset, mask, true);

    return result.isEmpty() ? XrefDescription() : result.first();
}

QList<XrefDescription> RizinWrapper::getXRefs(RVA addr, bool to, bool whole_function,
                                              const QString &filterType)
{
    QList<XrefDescription> xrefList = QList<XrefDescription>();

    RzList *xrefs = nullptr;

    if (to) {
        xrefs = rz_analysis_xrefs_get_to(core->analysis, addr);
    } else {
        xrefs = rz_analysis_xrefs_get_from(core->analysis, addr);
    }

    RzListIter *it;
    RzAnalysisXRef *xref;
    CutterRzListForeach (xrefs, it, RzAnalysisXRef, xref) {
        XrefDescription xd;
        xd.from = xref->from;
        xd.to = xref->to;
        xd.type = rz_analysis_xrefs_type_tostring(xref->type);

        if (!filterType.isNull() && filterType != xd.type) {
            continue;
        }
        if (!whole_function && !to && xd.from != addr) {
            continue;
        }

        char *from = rz_core_addr_get_name_delta(core, xd.from);
        if (from) {
            xd.fromStr = QString::fromUtf8(from);
            free(from);
        } else {
            xd.fromStr = rzAddressString(xd.from);
        }

        xd.toStr = this->flagAt(xd.to);

        xrefList << xd;
    }
    rz_list_free(xrefs);
    return xrefList;
}

QString RizinWrapper::getXRefCommentAt(RVA offset)
{

    QString commentStr;
    char *comment = rz_core_get_xref_comment(core, offset);
    if (comment) {
        commentStr = QString::fromUtf8(comment);
    }
    free(comment);
    return commentStr;
}

void RizinWrapper::addGlobalVariable(RVA offset, QString name, const QString &typ)
{
    name = sanitizeStringForCommand(name);

    char *errmsg = nullptr;
    RzType *globType = rz_type_parse_string_single(rz_analysis_get_type_db(core->analysis)->parser,
                                                   typ.toStdString().c_str(), &errmsg);
    if (errmsg) {
        qWarning() << tr("Error parsing type: \"%1\" message: ").arg(typ) << errmsg;
        free(errmsg);
        return;
    }
    if (!rz_analysis_var_global_create(core->analysis, name.toStdString().c_str(), globType,
                                       offset)) {
        qWarning() << tr("Error creating global variable: \"%1\"").arg(name);
        return;
    }

    post(&RizinWrapper::globalVarsChanged);
}

void RizinWrapper::modifyGlobalVariable(RVA offset, QString name, const QString &typ)
{
    name = sanitizeStringForCommand(name);

    RzAnalysisVarGlobal *glob = rz_analysis_var_global_get_byaddr_at(core->analysis, offset);
    if (!glob) {
        return;
    }
    // Compare if the name is not the same - also rename it
    if (name.compare(glob->name)) {
        // renaming frees glob->name
        const QByteArray oldName = QByteArray(glob->name);
        rz_analysis_var_global_rename(core->analysis, oldName.constData(),
                                      name.toUtf8().constData());
    }
    char *errmsg = nullptr;
    RzType *globType = rz_type_parse_string_single(rz_analysis_get_type_db(core->analysis)->parser,
                                                   typ.toStdString().c_str(), &errmsg);
    if (errmsg) {
        qWarning() << tr("Error parsing type: \"%1\" message: ").arg(typ) << errmsg;
        free(errmsg);
        return;
    }
    rz_analysis_var_global_set_type(glob, globType);

    post(&RizinWrapper::globalVarsChanged);
}

void RizinWrapper::delGlobalVariable(QString name)
{
    name = sanitizeStringForCommand(name);

    rz_analysis_var_global_delete_byname(core->analysis, name.toStdString().c_str());

    post(&RizinWrapper::globalVarsChanged);
}

void RizinWrapper::delGlobalVariable(RVA offset)
{

    rz_analysis_var_global_delete_byaddr_at(core->analysis, offset);

    post(&RizinWrapper::globalVarsChanged);
}

QString RizinWrapper::getGlobalVariableType(QString name)
{
    name = sanitizeStringForCommand(name);

    const RzAnalysisVarGlobal *glob =
            rz_analysis_var_global_get_byname(core->analysis, name.toStdString().c_str());
    if (!glob) {
        return QString("");
    }
    const char *gtype = rz_type_as_string(rz_analysis_get_type_db(core->analysis), glob->type);
    if (!gtype) {
        return QString("");
    }
    return QString(gtype);
}

QString RizinWrapper::getGlobalVariableType(RVA offset)
{

    const RzAnalysisVarGlobal *glob = rz_analysis_var_global_get_byaddr_at(core->analysis, offset);
    if (!glob) {
        return QString("");
    }
    const char *gtype = rz_type_as_string(rz_analysis_get_type_db(core->analysis), glob->type);
    if (!gtype) {
        return QString("");
    }
    return QString(gtype);
}

void RizinWrapper::addFlag(RVA offset, QString name, RVA size)
{
    name = sanitizeStringForCommand(name);

    rz_flag_set(core->flags, name.toStdString().c_str(), offset, size);
    post(&RizinWrapper::flagsChanged);
}

QString RizinWrapper::listFlagsAsStringAt(RVA addr)
{

    char *flagList = rz_flag_get_liststr(core->flags, addr);
    QString result = fromOwnedCharPtr(flagList);
    return result;
}

QString RizinWrapper::nearestFlag(RVA offset, RVA *flagOffsetOut)
{

    auto r = rz_flag_get_at(core->flags, offset, true);
    if (!r) {
        return {};
    }
    if (flagOffsetOut) {
        *flagOffsetOut = r->offset;
    }
    return r->name;
}

void RizinWrapper::addMark(RVA from, RVA to, const QString &name, const QString &comment,
                           QColor color)
{

    auto m = rz_mark_set(core->marks, name.toStdString().c_str(), from, to);
    if (m) {
        rz_mark_item_set_comment(m, comment.toStdString().c_str());
        rz_mark_item_set_color(m, color.name().toStdString().c_str());
    }
    post(&RizinWrapper::marksChanged);
}

void RizinWrapper::delMark(const QString &name)
{

    auto m = rz_mark_get(core->marks, name.toStdString().c_str());
    if (m) {
        rz_mark_unset(core->marks, m);
    }
    post(&RizinWrapper::marksChanged);
}

QList<MarkDescription> RizinWrapper::convertMarks(RzList *marks)
{
    QList<MarkDescription> markList;

    RzListIter *it;
    RzMarkItem *mark;
    CutterRzListForeach (marks, it, RzMarkItem, mark) {
        MarkDescription desc;
        desc.from = mark->from;
        desc.to = mark->to;
        desc.name = mark->name;
        desc.realname = mark->realname;
        desc.comment = mark->comment;
        desc.color = mark->color ? QColor(mark->color) : QColor(Qt::black);

        markList.append(desc);
    }
    rz_list_free(marks);
    return markList;
}

QList<MarkDescription> RizinWrapper::getMarks()
{
    return convertMarks(rz_mark_all_list(core->marks));
}

QList<MarkDescription> RizinWrapper::getMarksAt(RVA addr)
{
    return convertMarks(rz_mark_get_all_off(core->marks, addr));
}

QColor RizinWrapper::getBlendedMarksColorAt(RVA addr)
{
    const auto &marks = getMarksAt(addr);
    QListIterator<MarkDescription> it(marks);
    it.toBack();

    double r = 0, g = 0, b = 0, a = 0;
    bool first = true;

    // Iterate in reverse because the oldest/first mark is at the end
    while (it.hasPrevious()) {
        const auto mark = it.previous();
        const QColor c = mark.color;
        if (!c.isValid()) {
            continue;
        }

        const double cr = c.redF(), cg = c.greenF(), cb = c.blueF();
        if (first) {
            r = cr, g = cg, b = cb, a = markAlphaF;
            first = false;
        } else {
            const double aOut = markAlphaF + a * (1.0 - markAlphaF);
            r = (cr * markAlphaF + r * a * (1.0 - markAlphaF)) / aOut;
            g = (cg * markAlphaF + g * a * (1.0 - markAlphaF)) / aOut;
            b = (cb * markAlphaF + b * a * (1.0 - markAlphaF)) / aOut;
            a = aOut;
        }
    }
    return first ? QColor() : QColor::fromRgbF(r, g, b, a);
}

void RizinWrapper::handleREvent(int type, void *data)
{
    switch (type) {
    case RZ_EVENT_CLASS_NEW: {
        auto ev = reinterpret_cast<RzEventClass *>(data);
        post(&RizinWrapper::classNew, QString::fromUtf8(ev->name));
        break;
    }
    case RZ_EVENT_CLASS_DEL: {
        auto ev = reinterpret_cast<RzEventClass *>(data);
        post(&RizinWrapper::classDeleted, QString::fromUtf8(ev->name));
        break;
    }
    case RZ_EVENT_CLASS_RENAME: {
        auto ev = reinterpret_cast<RzEventClassRename *>(data);
        post(&RizinWrapper::classRenamed, QString::fromUtf8(ev->name_old),
             QString::fromUtf8(ev->name_new));
        break;
    }
    case RZ_EVENT_CLASS_ATTR_SET: {
        auto ev = reinterpret_cast<RzEventClassAttrSet *>(data);
        post(&RizinWrapper::classAttrsChanged, QString::fromUtf8(ev->attr.class_name));
        break;
    }
    case RZ_EVENT_CLASS_ATTR_DEL: {
        auto ev = reinterpret_cast<RzEventClassAttr *>(data);
        post(&RizinWrapper::classAttrsChanged, QString::fromUtf8(ev->class_name));
        break;
    }
    case RZ_EVENT_CLASS_ATTR_RENAME: {
        auto ev = reinterpret_cast<RzEventClassAttrRename *>(data);
        post(&RizinWrapper::classAttrsChanged, QString::fromUtf8(ev->attr.class_name));
        break;
    }
    case RZ_EVENT_DEBUG_PROCESS_FINISHED: {
        auto ev = reinterpret_cast<RzEventDebugProcessFinished *>(data);
        post(&RizinWrapper::debugProcessFinished, ev->pid);
        break;
    }
    default:
        break;
    }
}

void RizinWrapper::triggerFlagsChanged()
{
    post(&RizinWrapper::flagsChanged);
}

void RizinWrapper::triggerVarsChanged()
{
    post(&RizinWrapper::varsChanged);
}

void RizinWrapper::triggerFunctionRenamed(const RVA offset, const QString &newName)
{
    post(&RizinWrapper::functionRenamed, offset, newName);
}

void RizinWrapper::loadPDB(const QString &file)
{

    rz_core_bin_pdb_load(core, file.toUtf8().constData());
}

void RizinWrapper::applyDwarf()
{

    rz_core_bin_apply_dwarf(core, rz_bin_cur(core->bin));
}

QList<DisassemblyLine> RizinWrapper::disassembleLines(RVA offset, int lines, bool rzil)
{

    auto vec = fromOwned(
            rz_pvector_new(reinterpret_cast<RzPVectorFree>(rz_analysis_disasm_text_free)));
    if (!vec) {
        return {};
    }

    {
        auto restoreSeek = seekTemp(offset);
        if (core->cons->is_html) {
            core->cons->is_html = false;
            core->cons->was_html = true;
        }
        // keep cbytes off a really zoomed out view might need to read past current block.
        if (rzil) {
            RzCoreILPrintOptions options = {};
            options.cbytes = false;
            options.colorize = rz_config_get_i(core->config, "scr.color") > 0;
            options.unicode = true;
            options.vec = vec.get();
            rz_core_il_print_rzil(core, offset, core->block, core->blocksize, lines, &options);
        } else {
            RzCoreDisasmOptions options = {};
            options.cbytes = 0;
            options.vec = vec.get();
            rz_core_print_disasm(core, offset, core->block, core->blocksize, lines, nullptr,
                                 &options);
        }
    }

    QList<DisassemblyLine> r;
    for (const auto &t : CutterPVector<RzAnalysisDisasmText>(vec.get())) {
        QString text = t->text;
        // colored RzIL ends each line with a newline, which would show as an empty line
        if (rzil && text.endsWith('\n')) {
            text.chop(1);
        }
        const QStringList tokens = text.split('\n');
        // text might contain multiple lines
        // so we split them and keep only one
        // arrow/jump to addr.
        for (const auto &tok : tokens) {
            DisassemblyLine line;
            line.offset = t->offset;
            line.text = ansiEscapeToHtml(tok);
            line.arrow = t->arrow;
            r << line;
            // only the first one.
            t->arrow = RVA_INVALID;
        }
    }
    return r;
}

QString RizinWrapper::hexdump(RVA address, int size, HexdumpFormats format)
{

    char *res = nullptr;
    switch (format) {
    case HexdumpFormats::Normal:
        res = rz_core_print_hexdump_or_hexdiff_str(core, RZ_OUTPUT_MODE_STANDARD, address, size,
                                                   false);
        break;
    case HexdumpFormats::Half:
        res = rz_core_print_dump_str(core, RZ_OUTPUT_MODE_STANDARD, address, 2, size,
                                     RZ_CORE_PRINT_FORMAT_TYPE_HEXADECIMAL);
        break;
    case HexdumpFormats::Word:
        res = rz_core_print_dump_str(core, RZ_OUTPUT_MODE_STANDARD, address, 4, size,
                                     RZ_CORE_PRINT_FORMAT_TYPE_HEXADECIMAL);
        break;
    case HexdumpFormats::Quad:
        res = rz_core_print_dump_str(core, RZ_OUTPUT_MODE_STANDARD, address, 8, size,
                                     RZ_CORE_PRINT_FORMAT_TYPE_HEXADECIMAL);
        break;
    case HexdumpFormats::Signed:
        res = rz_core_print_dump_str(core, RZ_OUTPUT_MODE_STANDARD, address, 1, size,
                                     RZ_CORE_PRINT_FORMAT_TYPE_INTEGER);
        break;
    case HexdumpFormats::Octal:
        res = rz_core_print_dump_str(core, RZ_OUTPUT_MODE_STANDARD, address, 1, size,
                                     RZ_CORE_PRINT_FORMAT_TYPE_OCTAL);
        break;
    }

    return fromOwnedCharPtr(res);
}

QByteArray RizinWrapper::hexStringToBytes(const QString &hex)
{
    const QByteArray hexChars = hex.toUtf8();
    QByteArray bytes;
    bytes.resize(hexChars.length() / 2 + 1);
    const int size = rz_hex_str2bin(hexChars.constData(), reinterpret_cast<ut8 *>(bytes.data()));
    if (size < 0) {
        return {};
    }
    bytes.resize(size);
    return bytes;
}

QString RizinWrapper::bytesToHexString(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes.toHex());
}

void RizinWrapper::loadScript(const QString &scriptname)
{
    rz_core_cmd_file(core, scriptname.toUtf8().constData());
    rz_cons_flush(core->cons);
    post(&RizinWrapper::reset);
}

bool RizinWrapper::isFileLoaded()
{

    const RzList *descs = rz_id_storage_list(core->io->files);
    return rz_list_empty(descs);
}

QString RizinWrapper::getRizinVersionReadable(const char *program)
{
    return fromOwnedCharPtr(rz_version_str(core->sys_path, program));
}

QString RizinWrapper::getVersionInformation()
{
    int i;
    QString versionInfo;
    const struct Vcs
    {
        const char *name;
        const char *(*callback)();
    } vcs[] = { { "rz_arch", &rz_arch_version },
                { "rz_lib", &rz_lib_version },
                { "rz_egg", &rz_egg_version },
                { "rz_bin", &rz_bin_version },
                { "rz_cons", &rz_cons_version },
                { "rz_flag", &rz_flag_version },
                { "rz_core", &rz_core_version },
                { "rz_crypto", &rz_crypto_version },
                { "rz_debug", &rz_debug_version },
                { "rz_hash", &rz_hash_version },
                { "rz_io", &rz_io_version },
#if !USE_LIB_MAGIC
                { "rz_magic", &rz_magic_version },
#endif
                { "rz_reg", &rz_reg_version },
                { "rz_sign", &rz_sign_version },
                { "rz_search", &rz_search_version },
                { "rz_syscall", &rz_syscall_version },
                { "rz_util", &rz_util_version },
                /* ... */
                { nullptr, nullptr } };
    versionInfo.append(getRizinVersionReadable());
    versionInfo.append("\n");
    for (i = 0; vcs[i].name; i++) {
        struct Vcs const *v = &vcs[i];
        const char *name = v->callback();
        versionInfo.append(QString("%1 %2\n").arg(name, v->name));
    }
    return versionInfo;
}

QStringList RizinWrapper::getColorThemes()
{
    QStringList r;

    RzPVector *themesList = rz_core_get_themes(core);
    if (!themesList) {
        return r;
    }
    for (const auto &th : CutterPVector<char>(themesList)) {
        r << fromOwnedCharPtr(rz_str_trim_dup(th));
    }
    rz_pvector_free(themesList);
    return r;
}

QHash<QString, QColor> RizinWrapper::getTheme()
{
    QHash<QString, QColor> theme;
    for (int i = 0;; ++i) {
        const char *k = rz_cons_pal_get_name(core->cons, i);
        if (!k) {
            break;
        }
        const RzColor color = rz_cons_pal_get_i(core->cons, i);
        theme.insert(k, QColor(color.r, color.g, color.b));
    }
    return theme;
}

QStringList RizinWrapper::getThemeKeys()
{
    QStringList stringList;
    for (int i = 0;; ++i) {
        const char *k = rz_cons_pal_get_name(core->cons, i);
        if (!k) {
            break;
        }
        stringList << k;
    }
    return stringList;
}

bool RizinWrapper::setColor(const QString &key, const QString &color)
{
    if (!rz_cons_pal_set(core->cons, key.toUtf8().constData(), color.toUtf8().constData())) {
        return false;
    }
    rz_cons_pal_update_event(core->cons);
    return true;
}

QString RizinWrapper::getColorNameFromOp(ut32 opType)
{

    return rz_print_color_op_type(core->print, opType);
}

QString RizinWrapper::ansiEscapeToHtml(const QString &text)
{
    int len;
    QString r = text;
    r.replace("\t", "        ");
    char *html = rz_cons_html_filter(core->cons, r.toUtf8().constData(), &len);
    if (!html) {
        return {};
    }
    r = QString::fromUtf8(html, len);
    rz_mem_free(html);
    return r;
}

void RizinWrapper::setIOCache(bool enabled)
{
    if (enabled) {
        // disable write mode when cache is enabled
        setWriteMode(false);
    }
    setConfig("io.cache", enabled);

    post(&RizinWrapper::ioCacheChanged, enabled);
    post(&RizinWrapper::ioModeChanged);
}

bool RizinWrapper::isIOCacheEnabled()
{
    return getConfigb("io.cache");
}

void RizinWrapper::commitWriteCache()
{

    // Temporarily disable cache mode
    TempConfig tempConfig;
    tempConfig.set("io.cache", false);
    // Reopening frees the current descriptor, so only its fd is kept.
    const RzIODesc *desc = core->io->desc;
    const bool reopen = !isWriteModeEnabled() && desc;
    const int fd = desc ? desc->fd : -1;
    if (reopen) {
        rz_core_io_file_reopen(core, fd, RZ_PERM_RW);
    }
    rz_io_cache_commit(core->io, 0, UT64_MAX);
    rz_core_block_read(core);
    if (reopen) {
        rz_core_io_file_open(core, fd);
    }
}

void RizinWrapper::resetWriteCache()
{
    rz_io_cache_reset(core->io, core->io->cached);
}

// Enable or disable write-mode. Avoid unecessary changes if not need.
void RizinWrapper::setWriteMode(bool enabled)
{
    const bool writeModeState = isWriteModeEnabled();

    if (writeModeState == enabled && !this->isIOCacheEnabled()) {
        // New mode is the same as current and IO Cache is disabled. Do nothing.
        return;
    }

    // Change from read-only to write-mode
    const RzIODesc *desc = core->io->desc;
    if (desc) {
        if (enabled) {
            if (!writeModeState) {
                rz_core_io_file_reopen(core, desc->fd, RZ_PERM_RW);
            }
        } else {
            // Change from write-mode to read-only
            rz_core_io_file_open(core, desc->fd);
        }
    }
    // Disable cache mode because we specifically set write or
    // read-only modes.
    if (this->isIOCacheEnabled()) {
        setIOCache(false);
    }
    post(&RizinWrapper::writeModeChanged, enabled);
    post(&RizinWrapper::ioModeChanged);
}

bool RizinWrapper::isWriteModeEnabled()
{

    RzListIter *it;
    RzCoreFile *cf;
    CutterRzListForeach (core->files, it, RzCoreFile, cf) {
        const RzIODesc *desc = rz_io_desc_get(core->io, cf->fd);
        if (!desc) {
            continue;
        }
        if (desc->perm & RZ_PERM_W) {
            return true;
        }
    }
    return false;
}

bool RizinWrapper::hasUncommitedChanges()
{

    for (auto c : CutterPVector<RzIOCache>(&core->io->cache)) {
        if (!c->written) {
            return false;
        }
    }
    return true;
}

QStringList RizinWrapper::getDisassemblyPreview(RVA address, int num_of_lines)
{
    QList<DisassemblyLine> disassemblyLines;
    {
        // temporarily simplify the disasm output to get it colorful and simple to read
        TempConfig tempConfig;
        tempConfig.set("scr.color", COLOR_MODE_16M)
                .set("asm.lines", false)
                .set("asm.var", false)
                .set("asm.comments", false)
                .set("asm.bytes", false)
                .set("asm.lines.fcn", false)
                .set("asm.lines.out", false)
                .set("asm.lines.bb", false)
                .set("asm.bb.line", false);

        disassemblyLines = disassembleLines(address, num_of_lines + 1);
    }
    QStringList disasmPreview;
    for (const DisassemblyLine &line : std::as_const(disassemblyLines)) {
        disasmPreview << line.text;
        if (disasmPreview.length() >= num_of_lines) {
            disasmPreview << "...";
            break;
        }
    }
    if (!disasmPreview.isEmpty()) {
        return disasmPreview;
    } else {
        return QStringList();
    }
}

QString RizinWrapper::getHexdumpPreview(RVA address, int size)
{
    // temporarily simplify the disasm output to get it colorful and simple to read
    TempConfig tempConfig;
    tempConfig.set("scr.color", COLOR_MODE_16M)
            .set("asm.offset", true)
            .set("hex.header", false)
            .set("hex.cols", 16);
    return ansiEscapeToHtml(hexdump(address, size, HexdumpFormats::Normal))
            .replace(QLatin1Char('\n'), "<br>");
}

QByteArray RizinWrapper::ioRead(RVA addr, int len)
{

    QByteArray array;

    if (len <= 0) {
        return array;
    }

    /* Zero-copy */
    array.resize(len);
    if (!rz_io_read_at_mapped(core->io, addr, reinterpret_cast<ut8 *>(array.data()), len)) {
        array.fill(0xff);
    }

    return array;
}

QStringList RizinWrapper::getConfigVariableSpaces(const QString &key)
{

    RzList *list = rz_core_config_in_space(core, key.toUtf8().constData());
    if (!list) {
        return {};
    }

    QStringList stringList;
    for (const auto &x : CutterRzList<char>(list)) {
        stringList << x;
    }
    rz_list_free(list);
    return stringList;
}

void RizinWrapper::resetConfig()
{

    rz_core_config_init(core);
}

char *RizinWrapper::getTextualGraphAt(RzCoreGraphType type, RzCoreGraphFormat format, RVA address)
{

    char *string = nullptr; // NOLINT
    RzGraph *graph = rz_core_graph(core, type, address);
    if (!graph) {
        if (address == RVA_INVALID) {
            qWarning() << tr("Cannot get global graph");
        } else {
            qWarning() << tr("Cannot get graph at ") << rzAddressString(address);
        }
        return nullptr;
    }
    core->graph->is_callgraph = type == RZ_CORE_GRAPH_TYPE_FUNCALL;

    switch (format) {
    case RZ_CORE_GRAPH_FORMAT_CMD: {
        string = rz_graph_drawable_to_cmd(graph);
        break;
    }
    case RZ_CORE_GRAPH_FORMAT_DOT: {
        string = rz_core_graph_to_dot_str(core, graph);
        break;
    }
    case RZ_CORE_GRAPH_FORMAT_JSON:
        /* fall-thru */
    case RZ_CORE_GRAPH_FORMAT_JSON_DISASM: {
        string = rz_graph_drawable_to_json_str(graph, true);
        break;
    }
    case RZ_CORE_GRAPH_FORMAT_GML: {
        string = rz_graph_drawable_to_gml(graph);
        break;
    }
    default:
        break;
    }
    rz_graph_free(graph);

    if (!string) {
        qWarning() << tr("Failed to generate graph");
    }

    return string;
}

void RizinWrapper::writeGraphvizGraphToFile(const QString &path, const QString &format,
                                            RzCoreGraphType type, RVA address)
{
    TempConfig tempConfig;
    tempConfig.set("scr.color", false);
    tempConfig.set("graph.gv.format", format);

    auto filepath = path.toUtf8();

    if (!rz_core_graph_write(core, address, type, filepath)) {
        if (address == RVA_INVALID) {
            qWarning() << tr("Cannot get global graph");
        } else {
            qWarning() << tr("Cannot get graph at ") << rzAddressString(address);
        }
    }
}

void RizinWrapper::renameType(const QString &from, const QString &to)
{

    rz_core_types_rename(core, from.toUtf8().constData(), to.toUtf8().constData());

    post(&RizinWrapper::functionsChanged);
    post(&RizinWrapper::globalVarsChanged);
    post(&RizinWrapper::varsChanged);
}

void RizinWrapper::setTypeClass(const QString &type, const QString &typeClass)
{

    const RzTypeDB *typedb = rz_analysis_get_type_db(core->analysis);
    RzBaseType *btype = rz_type_db_get_base_type(typedb, type.toUtf8().constData());
    if (!btype) {
        return;
    }

    const QByteArray typeClassBytes = typeClass.toUtf8();
    const char *typeClassChar = typeClassBytes.constData();
    const RzTypeTypeclass typeclass = rz_type_typeclass_from_string(typeClassChar);

    if (typeclass == RZ_TYPE_TYPECLASS_NONE && strcmp(typeClassChar, "None")) {
        return;
    }
    rz_base_type_set_typeclass(btype, typeclass);
}
