#include "Session.h"

#include "common/AsyncTask.h"
#include "common/BasicInstructionHighlighter.h"
#include "common/Configuration.h"
#include "common/RizinTask.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <cassert>
#include <memory>
#include <rz_asm.h>
#include <rz_cmd.h>
#include <rz_socket.h>
#include <sdb.h>
#include <utility>

// Session() is the legacy accessor macro from Cutter.h, it would expand the constructor name below
// will be removed once Session() macro is removed
#undef Session

static Session *currentSession = nullptr;

Session *Session::instance()
{
    if (!currentSession) {
        currentSession = new Session();
    }
    return currentSession;
}

void Session::createInstance(bool loadRizinPlugins)
{
    assert(!currentSession);
    currentSession = new Session(loadRizinPlugins);
}

RizinWrapper *Session::getWrapper() const
{
    return wrapper;
}

RzCoreLocked Session::core()
{
    return RzCoreLocked(this);
}

/**
 * @brief Points rz-ghidra to the sleigh files shipped with packaged builds
 */
static void setBundledSleighHome(RizinLocked &rizin)
{
#if defined(APPIMAGE)                                                                              \
        || (defined(CUTTER_ENABLE_PACKAGING) && (defined(Q_OS_MACOS) || defined(Q_OS_WIN)))
    // AppImage: appdir/bin, macOS: Contents/MacOS, Windows: install dir
    QDir sleighHome(QCoreApplication::applicationDirPath());
#    if defined(APPIMAGE) || defined(Q_OS_MACOS)
    sleighHome.cdUp();
#    endif
#    ifdef Q_OS_MACOS
    sleighHome.cd("Resources");
#    endif
    sleighHome.cd("lib/rizin/plugins/rz_ghidra_sleigh");
    rizin->setConfig("ghidra.sleighhome", sleighHome.absolutePath());
#else
    Q_UNUSED(rizin)
#endif
}

Session::Session(bool loadRizinPlugins, QObject *parent)
    : QObject(parent)
#if QT_VERSION < QT_VERSION_CHECK(5, 14, 0)
      ,
      mutex(QMutex::Recursive)
#endif
{
    wrapper = new RizinWrapper(this);
    debugController = new DebugController(this);

    // Legacy relay for external plugins, see Session::flagsChanged
    QObject::connect(wrapper, &RizinWrapper::flagsChanged, this, &Session::flagsChanged);

    // Initialize graph node highlighter
    bbHighlighter = std::make_unique<BasicBlockHighlighter>();

    // Initialize Async tasks manager
    asyncTaskManager = new AsyncTaskManager(this);

    connect(wrapper, &RizinWrapper::reset, this, &Session::refreshAll);

    // Show a message box if the wrapper logs any message
    connect(wrapper, &RizinWrapper::log, this,
            [](LogLevel level, const QString &title, const QString &text) {
                // cannot directly execute a message box here because background threads aren't
                // allowed to touch GUI. so we just drop an event
                QTimer::singleShot(0, qApp, [=]() {
                    switch (level) {
                    case LogLevel::Error:
                        QMessageBox::critical(nullptr, title, text);
                        break;
                    case LogLevel::Warning:
                        QMessageBox::warning(nullptr, title, text);
                        break;
                    case LogLevel::Info:
                        QMessageBox::information(nullptr, title, text);
                        break;
                    }
                });
            });

    {
        auto rizin = lock();
        rizin->initialize(loadRizinPlugins);
        rizin->setSettings();
        setBundledSleighHome(rizin);
    }
    // the saved configuration first, so the user's cutterrc can override it
    Config()->applyTo(this);
    loadCutterRC();

    QObject::connect(Config(), &Configuration::colorThemeChanged, this,
                     [this]() { Config()->applyColorTheme(this); });
    QObject::connect(Config(), &Configuration::rizinConfigChanged, this,
                     [this](const QString &key, const QVariant &value) {
                         auto rizin = lock();
                         rizin->setConfig(key, value);
                     });
    QObject::connect(Config(), &Configuration::rizinSettingsReset, this, [this]() {
        {
            auto rizin = lock();
            rizin->setSettings();
        }
        Config()->applyTo(this);
    });
}

Session::~Session()
{
    // Background tasks still use the core, stop them before it is freed
    asyncTaskManager->interruptAndWait();
    if (coreBed) {
        wrapper->handleSleepEnd(coreBed);
        coreBed = nullptr;
    }
}

RizinLocked Session::lock()
{
    return RizinLocked(this);
}

QDir Session::getCutterRCDefaultDirectory() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QVector<QString> Session::getCutterRCFilePaths() const
{
    QVector<QString> result;
    result.push_back(QFileInfo(QDir::home(), ".cutterrc").absoluteFilePath());
    const QStringList locations =
            QStandardPaths::standardLocations(QStandardPaths::AppConfigLocation);
    for (auto &location : locations) {
        result.push_back(QFileInfo(QDir(location), ".cutterrc").absoluteFilePath());
    }
    result.push_back(QFileInfo(getCutterRCDefaultDirectory(), "rc")
                             .absoluteFilePath()); // File in config editor is from this path
    return result;
}

void Session::loadCutterRC()
{
    const auto result = getCutterRCFilePaths();
    for (auto &cutterRCFilePath : result) {
        auto cutterRCFileInfo = QFileInfo(cutterRCFilePath);
        if (!cutterRCFileInfo.exists() || !cutterRCFileInfo.isFile()) {
            continue;
        }
        qInfo() << tr("Loading initialization file from ") << cutterRCFilePath;
        LOCK(this, {
            rz_core_cmd_file(rizin.core(), cutterRCFilePath.toUtf8().constData());
            rz_cons_flush(rizin.core()->cons);
        });
    }
}

void Session::loadDefaultCutterRC()
{
    auto cutterRCFilePath = QFileInfo(getCutterRCDefaultDirectory(), "rc").absoluteFilePath();
    const auto cutterRCFileInfo = QFileInfo(cutterRCFilePath);
    if (!cutterRCFileInfo.exists() || !cutterRCFileInfo.isFile()) {
        return;
    }
    qInfo() << tr("Loading initialization file from ") << cutterRCFilePath;
    auto rizin = this->lock();
    rz_core_cmd_file(rizin.core(), cutterRCFilePath.toUtf8().constData());
    rz_cons_flush(rizin.core()->cons);
}

bool Session::asyncTask(std::function<void *(RzCore *)> fcn, std::shared_ptr<RizinTask> &task)
{
    if (task) {
        return false;
    }

    auto rizin = this->lock();
    const RVA offset = rizin->getOffset();
    task = std::shared_ptr<RizinTask>(new RizinFunctionTask(this, std::move(fcn), true));
    connect(task.get(), &RizinTask::finished, task.get(), [this, offset, task]() {
        auto rizin = this->lock();

        if (offset != rizin->getOffset()) {
            rizin->updateSeek();
        }
    });

    return true;
}

void Session::functionTask(std::function<void *(RzCore *)> fcn)
{
    auto task = std::unique_ptr<RizinTask>(new RizinFunctionTask(this, std::move(fcn), true));
    task->startTask();
    task->joinTask();
}

QString Session::cmdTask(const QString &str)
{
    RizinCmdTask task(this, str);
    task.startTask();
    task.joinTask();
    return task.getResult();
}

void Session::interrupt()
{
    wrapper->interrupt();
}

void Session::showMemoryWidget()
{
    emit showMemoryWidgetRequested();
}

void Session::seekAndShow(ut64 offset)
{
    {
        auto rizin = this->lock();
        rizin->seek(offset);
    }
    emit showAddressRequested(offset);
}

void Session::seekAndShow(const QString &offset)
{
    RVA addr;
    {
        auto rizin = this->lock();
        rizin->seek(offset);
        addr = rizin->math(offset);
    }
    emit showAddressRequested(addr);
}

void Session::setGraphEmpty(bool empty)
{
    emptyGraph = empty;
}

bool Session::isGraphEmpty() const
{
    return emptyGraph;
}

void Session::showTypeInTypesWidget(const QString &typeName)
{
    emit showTypeRequested(typeName);
}

void Session::message(const QString &msg, bool debug)
{
    if (msg.isEmpty()) {
        return;
    }
    if (debug) {
        qDebug() << msg;
        emit newDebugMessage(msg);
        return;
    }
    emit newMessage(msg);
}

BasicBlockHighlighter *Session::getBBHighlighter()
{
    return bbHighlighter.get();
}

BasicInstructionHighlighter *Session::getBIHighlighter()
{
    return &biHighlighter;
}

void Session::triggerRefreshAll()
{
    emit refreshAll();
}

void Session::triggerAsmOptionsChanged()
{
    emit asmOptionsChanged();
}

void Session::triggerGraphOptionsChanged()
{
    emit graphOptionsChanged();
}

void Session::triggerDebugOptionsChanged()
{
    emit debugOptionsChanged();
}

void Session::triggerAnalysisOptionsChanged()
{
    emit analysisOptionsChanged();
}

void Session::triggerSymbolsOptionsChanged()
{
    emit symbolsOptionsChanged();
}

RizinLocked::RizinLocked(Session *session) : session(session)
{
    lock();
}

RizinLocked::RizinLocked(RizinLocked &&other) noexcept
    : session(other.session), locked(other.locked)
{
    // the moved-from object no longer owns the lock, its destructor does nothing
    other.locked = false;
}

RizinLocked::~RizinLocked()
{
    unlock();
}

void RizinLocked::unlock()
{
    if (!locked) {
        return;
    }
    std::vector<std::function<void()>> pendingSignals;
    assert(session->lockDepth > 0);
    session->lockDepth--;
    if (session->lockDepth == 0) {
        pendingSignals = std::exchange(session->wrapper->pendingSignals, {});
        session->wrapper->lockOwner = nullptr;
        // put the core to sleep so that background RzCoreTasks can run while nobody holds the lock
        session->coreBed = session->wrapper->handleSleepBegin();
    }
    locked = false;
    session->mutex.unlock();

    // emit the signals posted while the lock was held, slots are free to lock again
    for (const auto &emitSignal : pendingSignals) {
        emitSignal();
    }
}

void RizinLocked::lock()
{
    if (locked) {
        return;
    }
    session->mutex.lock();
    locked = true;
    assert(session->lockDepth >= 0);
    session->lockDepth++;
    // coreBed is null until RizinWrapper::initialize() has created the core
    if (session->lockDepth == 1) {
        if (session->coreBed) {
            session->wrapper->handleSleepEnd(session->coreBed);
            session->coreBed = nullptr;
        }
        session->wrapper->lockOwner = QThread::currentThread();
    }
}

RzCore *RizinLocked::core()
{
    assert(locked && "Cannot access RzCore after unlock(), must lock() before");
    return session->wrapper->core;
}

RizinWrapper *RizinLocked::operator->() &
{
    assert(locked && "Cannot access RizinWrapper after unlock(), must lock() before");
    return session->wrapper;
}