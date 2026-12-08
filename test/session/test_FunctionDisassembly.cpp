/**
 * @file test_FunctionDisassembly.cpp
 * @brief Tests function disassembly export.
 */

#include "TestEnv.h"

#include <QRegularExpression>
#include <QTemporaryFile>

namespace {

bool addBlock(RzAnalysis *analysis, RzAnalysisFunction *function, RVA addr, ut64 size)
{
    auto *block = rz_analysis_create_block(analysis, addr, size);
    if (!block) {
        return false;
    }
    rz_analysis_block_analyze_ops(block);
    rz_analysis_function_add_block(function, block);
    rz_analysis_block_unref(block);
    return true;
}

} // namespace

class TestFunctionDisassembly : public QObject
{
    Q_OBJECT

private slots:
    void exportSplitFunction();
};

/**
 * @brief Export all instructions in a split function, skip unrelated blocks, and reject large gaps.
 */
void TestFunctionDisassembly::exportSplitFunction()
{
    constexpr char x86Nop = '\x90';
    constexpr char x86Int3 = '\xcc';
    constexpr char x86Ret = '\xc3';
    constexpr int start = 0x100;
    constexpr int nopCount = 300;
    constexpr int gap = start + nopCount;
    constexpr int tail = gap + 8;
    constexpr int distantTail = tail + 8192;

    QByteArray bytes(distantTail + 1, x86Int3);
    bytes.replace(start, nopCount, QByteArray(nopCount, x86Nop));
    bytes[tail] = x86Ret;
    bytes[distantTail] = x86Ret;
    QTemporaryFile file;
    QVERIFY(file.open());
    QCOMPARE(file.write(bytes), bytes.size());
    file.close();

    const auto core = CutterTest::core();
    QVERIFY(core->loadFile(file.fileName(), 0, 0, RZ_PERM_R, 0, false));
    core->setConfig("asm.arch", "x86");
    core->setConfig("asm.bits", 64);
    auto rizin = CutterTest::session()->lock();
    auto *analysis = rizin.core()->analysis;
    auto *split = rz_analysis_create_function(analysis, "split", start, RZ_ANALYSIS_FCN_TYPE_FCN);
    auto *middle = rz_analysis_create_function(analysis, "middle", gap, RZ_ANALYSIS_FCN_TYPE_FCN);
    QVERIFY(split);
    QVERIFY(middle);
    QVERIFY(addBlock(analysis, split, start, nopCount));
    QVERIFY(addBlock(analysis, split, tail, 1));
    QVERIFY(addBlock(analysis, middle, gap, tail - gap));

    const QString disassembly = rizin->getFunctionDisassembly(start + 1);
    QCOMPARE(disassembly.count(QRegularExpression(QStringLiteral("\\bnop\\b"))), nopCount);
    QVERIFY(disassembly.contains(QStringLiteral("ret")));
    QVERIFY(!disassembly.contains(QStringLiteral("int3")));

    QVERIFY(addBlock(analysis, split, distantTail, 1));
    QVERIFY(rizin->getFunctionDisassembly(start).isEmpty());
}

CUTTER_CORE_TEST_MAIN(TestFunctionDisassembly)

#include "test_FunctionDisassembly.moc"
