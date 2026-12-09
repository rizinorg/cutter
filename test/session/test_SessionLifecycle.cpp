/**
 * @file test_SessionLifecycle.cpp
 * @brief Tearing down a session while its background work is still running.
 *
 * Covers: Session teardown, AnalysisTask.
 */

#include "TestBins.h"
#include "TestEnv.h"

#include "common/AnalysisTask.h"

#include <QElapsedTimer>
#include <QScopeGuard>
#include <QTest>

#include <atomic>
#include <memory>

namespace {

constexpr int analysisStartTimeoutMs = 60000;
constexpr qint64 teardownTimeoutMs = 5000;

} // namespace

class TestSessionLifecycle : public QObject
{
    Q_OBJECT

private slots:
    void destroyingSessionStopsRunningAnalysisFirst();
};

/**
 * @brief Destroying the session stops the running analysis before freeing rizin.
 *
 * Regression: closing Cutter during analysis used to crash, because the analysis kept using the
 * freed rizin (seen under ASan).
 */
void TestSessionLifecycle::destroyingSessionStopsRunningAnalysisFirst()
{
    CUTTER_REQUIRE_BIN(const QString path, CutterTest::Bins::coreutilsLs());

    auto session = std::make_unique<Session>();
    LOCK(session, {
        rizin->initialize(false);
        rizin->setSettings();
    });

    InitialOptions options;
    options.filename = path;
    options.endian = InitialOptions::Endianness::Auto;
    options.analysisCmd = { { "aaaa", "Auto analysis (experimental)" } };

    std::atomic<bool> finished { false };
    auto task = std::make_shared<AnalysisTask>(session.get());
    task->setOptions(options);
    connect(
            task.get(), &AsyncTask::finished, task.get(), [&finished]() { finished = true; },
            Qt::DirectConnection);

    QObject context;
    bool analysisStarted = false;
    connect(task.get(), &AsyncTask::logChanged, &context, [&](const QString &log) {
        analysisStarted = analysisStarted || log.contains("Executing analysis");
    });

    const auto stopOnEarlyExit = qScopeGuard([&]() {
        if (session) {
            task->interrupt();
            task->wait();
        }
    });
    session->getAsyncTaskManager()->start(task);
    QTRY_VERIFY_WITH_TIMEOUT(analysisStarted, analysisStartTimeoutMs);
    if (finished) {
        QSKIP("analysis finished before the session could be destroyed");
    }

    QElapsedTimer teardown;
    teardown.start();
    session.reset();

    QVERIFY(finished);
    QVERIFY2(teardown.elapsed() < teardownTimeoutMs,
             "destroying the session waited for the analysis instead of interrupting it");
}

CUTTER_NO_CORE_TEST_MAIN(TestSessionLifecycle)
#include "test_SessionLifecycle.moc"
