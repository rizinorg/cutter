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
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>
#include <rz_heap_glibc.h>
#include <rz_project.h>
#include <type_traits>
#include <vector>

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
     * @brief Returns a pointer to the underlying Rizin core instance
     */
    RzCore *core();

private:
    // lock is held for the entire lifetime of the object, release it by ending the scope
    // a public unlock() would let code use the wrapper or a TempConfig while unlocked
    void unlock();
    void lock();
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

    /**
     * @brief Returns the wrapper only for connecting to its signals. (specifically for Python)
     *
     * It's const so its methods can't be called without the lock, use lock() for that. In C++,
     * prefer connect() which picks the sender itself.
     */
    const RizinWrapper *getWrapper() const;

    /**
     * @brief Creates a rizin core and sets it up.
     *
     * @param loadRizinPlugins load rizin plugins found in the plugin directories
     */
    explicit Session(bool loadRizinPlugins = true, QObject *parent = nullptr);
    ~Session() override;

    DebugController *debug() const { return debugController; }

    /**
     * @brief Connects to a signal of this session, its RizinWrapper or its DebugController,
     * picking the sender from the class of the signal
     */
    template<typename C, typename... Args, typename... Rest>
    QMetaObject::Connection connect(void (C::*signal)(Args...), Rest &&...rest)
    {
        return QObject::connect(signalSource<C>(), signal, std::forward<Rest>(rest)...);
    }
    /**
     * @brief Disconnects from a signal of this session, its RizinWrapper or its DebugController,
     * picking the sender from the class of the signal
     */
    template<typename C, typename... Args, typename... Rest>
    bool disconnect(void (C::*signal)(Args...), Rest &&...rest)
    {
        return QObject::disconnect(signalSource<C>(), signal, std::forward<Rest>(rest)...);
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

    Q_INVOKABLE void triggerRefreshAll();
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
    /**
     * @brief Object that emits the signals of class C
     *
     * RizinWrapper signals are only emitted after the session lock is released
     * (@see RizinWrapper::post), so a normal connection to the wrapper is safe.
     */
    template<typename C>
    C *signalSource()
    {
        if constexpr (std::is_base_of_v<RizinWrapper, C>) {
            return static_cast<C *>(wrapper);
        } else if constexpr (std::is_base_of_v<DebugController, C>) {
            return static_cast<C *>(debugController);
        } else {
            static_assert(std::is_base_of_v<Session, C>,
                          "Session can only connect signals of Session, RizinWrapper or "
                          "DebugController");
            return static_cast<C *>(this);
        }
    }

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
     * @brief Thread currently holding the lock, nullptr if none.
     */
    std::atomic<QThread *> lockOwner = nullptr;
    /**
     * @brief Wrapper signals posted while the lock was held, emitted after the outermost lock is
     * released so that slots never run with the lock held.
     */
    std::vector<std::function<void()>> pendingSignals;
    /**
     * @brief Handle returned by rz_interrupt_sleep_begin() while no RizinLocked holds the session.
     * The core's main task is put to sleep when the outermost lock is released, so that background
     * RzCoreTasks can run, and woken up again when the next outermost lock is taken.
     */
    void *coreBed = nullptr;
};

#endif // SESSION_H
