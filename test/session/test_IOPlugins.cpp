/**
 * @file test_IOPlugins.cpp
 * @brief Opening files with rizin's IO plugins (file://, zip://, ar://, malloc://, ...).
 *
 * Covers: AnalysisTask, RizinWrapper::loadFile.
 */

#include "TestBins.h"
#include "TestEnv.h"

#include "common/AnalysisTask.h"

#include <QTest>

#include <atomic>
#include <memory>

namespace {

/**
 * @brief Opens uri similar to how Cutter does it, without analysis.
 * @return whether it opened
 */
bool openInSession(Session *session, const QString &uri)
{
    InitialOptions options;
    options.filename = uri;
    options.endian = InitialOptions::Endianness::Auto;
    options.analysisCmd = {};

    std::atomic<bool> finished { false };
    auto task = std::make_shared<AnalysisTask>(session);
    task->setOptions(options);
    QObject::connect(
            task.get(), &AsyncTask::finished, task.get(), [&finished]() { finished = true; },
            Qt::DirectConnection);
    constexpr int openTimeoutMs = 60000;
    session->getAsyncTaskManager()->start(task);
    if (!QTest::qWaitFor([&finished]() { return finished.load(); }, openTimeoutMs)) {
        task->interrupt();
        task->wait();
        return false;
    }
    return !task->getOpenFileFailed();
}

std::unique_ptr<Session> newSession()
{
    auto session = std::make_unique<Session>();
    LOCK(session, {
        rizin->initialize(false);
        rizin->setSettings();
    });
    return session;
}

} // namespace

class TestIOPlugins : public QObject
{
    Q_OBJECT

private slots:
    void opensOnReadableBytes_data();
    void opensOnReadableBytes();
    void binaryWithEntryPointOpensThere();
};

void TestIOPlugins::opensOnReadableBytes_data()
{
    QTest::addColumn<QString>("bin");
    QTest::addColumn<QString>("uri");

    // %1 is the path of bin
    QTest::newRow("file") << CutterTest::Bins::helloX64() << "file://%1";
    QTest::newRow("nocache") << CutterTest::Bins::helloX64() << "nocache://%1";
    QTest::newRow("object file") << CutterTest::Bins::aarch64Object() << "file://%1";
    QTest::newRow("zip member") << CutterTest::Bins::classZip()
                                  << "zip://%1//research_data/experiment/decompiler/dumped_jar_dec/c.class";
    QTest::newRow("zip index") << CutterTest::Bins::classZip() << "zip://%1::0";
    QTest::newRow("apk") << CutterTest::Bins::helloApk() << "apk://%1";
    QTest::newRow("ar member") << CutterTest::Bins::gdbrArchive() << "ar://%1//core.o";
    QTest::newRow("srec") << CutterTest::Bins::helloSrec() << "srec://%1";
    QTest::newRow("ihex") << CutterTest::Bins::avrIhex() << "ihex://%1";
    QTest::newRow("malloc") << QString() << "malloc://4096";
}

/**
 * @brief Each IO plugin opens the file, and the views start on real bytes.
 *
 * Regression: object files and archive members opened at 0x0. There are no bytes there, so the
 * views showed only ff.
 *
 * To reproduce: open `ar://libgdbr.a//core.o` or an ELF `.o` file - the disassembly is all
 * "invalid".
 */
void TestIOPlugins::opensOnReadableBytes()
{
    QFETCH(const QString, bin);
    QFETCH(const QString, uri);

    QString target = uri;
    if (!bin.isEmpty()) {
        CUTTER_REQUIRE_BIN(const QString path, bin);
        target = uri.arg(path);
    }

    const auto session = newSession();
    QVERIFY2(openInSession(session.get(), target), qPrintable(target));

    LOCK(session, {
        RzCore *core = rizin.core();
        QVERIFY2(rz_io_is_valid_offset(core->io, core->offset, 0),
                 qPrintable(QString("no bytes at the start address 0x%1")
                                    .arg(core->offset, 0, 16)));
    });
}

/**
 * @brief A normal binary opens at its entry point.
 */
void TestIOPlugins::binaryWithEntryPointOpensThere()
{
    CUTTER_REQUIRE_BIN(const QString path, CutterTest::Bins::helloX64());

    const auto session = newSession();
    QVERIFY(openInSession(session.get(), "file://" + path));

    LOCK(session, {
        RzCore *core = rizin.core();
        const RzFlagItem *entry0 = rz_flag_get(core->flags, "entry0");
        QVERIFY(entry0);
        QCOMPARE(core->offset, entry0->offset);
    });
}

CUTTER_NO_CORE_TEST_MAIN(TestIOPlugins)
#include "test_IOPlugins.moc"
