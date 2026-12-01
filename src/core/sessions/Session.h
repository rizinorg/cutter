#ifndef SESSION_H
#define SESSION_H

#include "DebugController.h"
#include "RizinCpp.h"
#include "RizinWrapper.h"
#include "common/BasicBlockHighlighter.h"
#include "common/BasicInstructionHighlighter.h"
#include "common/Helpers.h"
#include "core/CutterCommon.h"

#include <QDebug>
#include <QDir>
#include <QErrorMessage>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QMutex>
#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>
#include <rz_heap_glibc.h>
#include <rz_project.h>
#include <type_traits>

class AsyncTaskManager;
class BasicInstructionHighlighter;
class RizinWrapper;
class RizinSignals;
class Decompiler;
class RizinTask;
class RizinCmdTask;
class RizinFunctionTask;

class Session;

#define LOCK(obj, ...)                                                                             \
    [&]() {                                                                                        \
        auto rizin = (obj)->lock();                                                                \
        __VA_ARGS__                                                                                \
    }()

class CUTTER_EXPORT RizinLocked
{
    Session *const session;
    bool locked = false;

public:
    explicit RizinLocked(Session *session);
    RizinLocked(const RizinLocked &) = delete;
    RizinLocked &operator=(const RizinLocked &) = delete;
    RizinLocked(RizinLocked &&) noexcept;
    ~RizinLocked();
    RizinWrapper *operator->() &;

    // Reduce chance of following misuse of Session()->lock()
    // rizinStruct* foo = rizin_func(Session()->lock()->something, arg);
    operator RzCore *() && = delete;
    RzCore *operator->() && = delete;

    /**
     * @brief Manually releases the lock before current scope ends, nothing happens if the mutex is
     * already unlocked
     */
    void unlock();

    /**
     * @brief Manually acquires the core lock, nothing happens if the mutex is already locked
     */
    void lock();

    /**
     * @brief Returns a pointer to the underlying Rizin core instance
     */
    // TODO: change name
    RzCore *core();
};

class CUTTER_EXPORT Session : public QObject
{
    Q_OBJECT
    friend class RizinTask;
    friend class DebugController;
    friend class RizinLocked;

public:
    using QObject::connect;
    using QObject::disconnect;

    // To be removed ===========================
    CUTTER_DEPRECATED("Only for legacy compatibility, will be removed")
    static Session *instance();
    CUTTER_DEPRECATED("Only for legacy compatibility, should not be used for anything other than "
                      "signal/slot connections")
    RizinWrapper *getWrapper() const;
    // =========================================

    explicit Session(QObject *parent = nullptr);
    ~Session() override;

    DebugController *debug() const { return debugController; }

    /**
     * @brief Generic connect function for autmatically connecting to either Session, RizinWrapper
     * or DebugController based on the signal provided
     */
    template<typename C, typename... Args, typename... Rest,
             typename = std::enable_if_t<std::is_base_of_v<Session, C>
                                         || std::is_base_of_v<RizinWrapper, C>
                                         || std::is_base_of_v<DebugController, C>>>
    QMetaObject::Connection connect(void (C::*signal)(Args...), Rest &&...rest)
    {
        if constexpr (std::is_base_of_v<RizinWrapper, C>) {
            // RizinWrapper signals are only emitted after the session lock is released
            // @see RizinWrapper::post, so a normal connection is safe here
            return QObject::connect(static_cast<C *>(wrapper), signal, std::forward<Rest>(rest)...);
        } else if constexpr (std::is_base_of_v<DebugController, C>) {
            return QObject::connect(static_cast<C *>(debugController), signal,
                                    std::forward<Rest>(rest)...);
        } else {
            return QObject::connect(static_cast<C *>(this), signal, std::forward<Rest>(rest)...);
        }
    }
    /**
     * @brief Generic connect function for autmatically disconnecting from either Session,
     * RizinWrapper or DebugController signal, based on the type of signal provided
     */
    template<typename C, typename... Args, typename... Rest,
             typename = std::enable_if_t<std::is_base_of_v<Session, C>
                                         || std::is_base_of_v<RizinWrapper, C>
                                         || std::is_base_of_v<DebugController, C>>>
    bool disconnect(void (C::*signal)(Args...), Rest &&...rest)
    {
        if constexpr (std::is_base_of_v<RizinWrapper, C>) {
            return QObject::disconnect(static_cast<C *>(wrapper), signal,
                                       std::forward<Rest>(rest)...);
        } else if constexpr (std::is_base_of_v<DebugController, C>) {
            return QObject::disconnect(static_cast<C *>(debugController), signal,
                                       std::forward<Rest>(rest)...);
        } else {
            return QObject::disconnect(static_cast<C *>(this), signal, std::forward<Rest>(rest)...);
        }
    }

    /**
     * @brief Executes a lambda function while holding the session lock.
     * Automatically locks before execution and guarantees unlocking when it goes out of scope.
     * Supports returning tuples, single values, or void.
     */
    template<typename Func>
    std::invoke_result_t<Func, RizinLocked &> withLock(Func &&func)
    {
        auto locked = this->lock();
        return std::forward<Func>(func)(locked);
    }

    [[nodiscard]] RizinLocked lock();

    void loadCutterRC();
    void loadDefaultCutterRC();
    QDir getCutterRCDefaultDirectory() const;
    AsyncTaskManager *getAsyncTaskManager() { return asyncTaskManager; }
    /**
     * @brief send a task to Rizin
     * @param fcn the task you want to execute
     * @return execute successful?
     */
    bool asyncTask(std::function<void *(RzCore *)> fcn, std::shared_ptr<RizinTask> &task);
    void functionTask(std::function<void *(RzCore *)> fcn);
    QString cmdTask(const QString &str);

    /**
     * @brief Ask the running Rizin operation to stop as soon as possible. Does not take the lock,
     * so it can be called from any thread while a task holds the session.
     */
    void interrupt();

    /**
     * @brief Raise a memory widget showing current offset, prefer last active
     * memory widget.
     */
    void showMemoryWidget();
    /**
     * @brief Seek to @p offset and raise a memory widget showing it.
     * @param offset
     */
    void seekAndShow(ut64 offset);
    /**
     * @brief @see TODO: where is this ??? CutterSession::show(ut64) ????
     * @param thing - addressable expression
     */
    void seekAndShow(const QString &thing);

    void setGraphEmpty(bool empty);
    bool isGraphEmpty() const;

    /**
     * @brief Highlight a specific type in the Types widget
     * @param typeName The name of the type to be shown
     */
    void showTypeInTypesWidget(const QString &typeName);

    void message(const QString &msg, bool debug = false);

    BasicBlockHighlighter *getBBHighlighter();
    BasicInstructionHighlighter *getBIHighlighter();

    void triggerRefreshAll();
    void triggerAsmOptionsChanged();
    void triggerGraphOptionsChanged();
    void triggerDebugOptionsChanged();
    void triggerAnalysisOptionsChanged();
    void triggerSymbolsOptionsChanged();

signals:
    void refreshAll();
    void refreshCodeViews();

    /**
     * emitted when config regarding disassembly display changes
     */
    void asmOptionsChanged();

    /**
     * emitted when config regarding graph display changes
     */
    void graphOptionsChanged();

    /**
     * emitted when config regarding analysis changes
     */
    void analysisOptionsChanged();

    /**
     * emitted when config regarding symbols changes (bin.dbginfo / pdb)
     */
    void symbolsOptionsChanged();

    /**
     * emitted when config regarding debug/esil changes
     */
    void debugOptionsChanged();

    void newMessage(const QString &msg);
    void newDebugMessage(const QString &msg);

    void showMemoryWidgetRequested();
    void showAddressRequested(RVA addr);

    /**
     * @brief emitted when a specific type is requested to be shown in the Types Widget
     */
    void showTypeRequested(const QString &typeName);

protected:
    AsyncTaskManager *asyncTaskManager;
    QErrorMessage msgBox;

    RizinWrapper *wrapper = nullptr;
    DebugController *debugController = nullptr;

#if QT_VERSION < QT_VERSION_CHECK(5, 14, 0)
    QMutex mutex;
#else
    QRecursiveMutex mutex;
#endif

private:
    bool emptyGraph = false;
    std::unique_ptr<BasicBlockHighlighter> bbHighlighter;
    BasicInstructionHighlighter biHighlighter;

    QVector<QString> getCutterRCFilePaths() const;

    /**
     * @brief Number of RizinLocked objects currently holding this session's (recursive) mutex.
     * Only modified while the mutex is held.
     */
    int lockDepth = 0;
    /**
     * @brief Handle returned by rz_interrupt_sleep_begin() while no RizinLocked holds the session.
     * The core's main task is put to sleep when the outermost lock is released, so that background
     * RzCoreTasks can run, and woken up again when the next outermost lock is taken.
     */
    void *coreBed = nullptr;
};

/**
 * @brief Fix for the legacy Core()->function() syntax, temporarily locks the wrapper and provides
 * access
 *
 * TODO: To be removed
 */
struct LegacyLock
{
    RizinLocked activeLock;

    LegacyLock(Session *session) : activeLock(session->lock()) {}

    RizinLocked &operator->() { return activeLock; }
};

#endif // SESSION_H
