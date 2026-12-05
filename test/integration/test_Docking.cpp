/**
 * @file test_Docking.cpp
 * @brief Cutter's dock behavior and shared display settings.
 *
 * Covers: CutterDockWidget, MainWindow dock handling, and Hexdump preferences.
 */

#include "TestBins.h"
#include "TestEnv.h"
#include "ViewHelpers.h"
#include "common/Configuration.h"
#include "core/MainWindow.h"
#include "dialogs/preferences/PreferencesDialog.h"
#include "shortcuts/ShortcutManager.h"
#include "widgets/CutterDockWidget.h"
#include "widgets/FunctionsWidget.h"
#include "widgets/HexdumpWidget.h"
#include "widgets/MemoryDockWidget.h"
#include "widgets/VisualNavbar.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsView>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScopeGuard>
#include <QTest>
#include <QTreeView>
#include <QVariant>
#include <QWindow>

namespace {

constexpr int moveStep = 40;

Qt::Key modifierKey(Qt::KeyboardModifier modifier)
{
    switch (modifier) {
    case Qt::ShiftModifier:
        return Qt::Key_Shift;
    case Qt::ControlModifier:
        return Qt::Key_Control;
    case Qt::AltModifier:
        return Qt::Key_Alt;
    case Qt::MetaModifier:
        return Qt::Key_Meta;
    default:
        return Qt::Key_unknown;
    }
}

} // namespace

class TestDocking : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void modifierHeldBlocksDockingWhileMoving();
    void closedExtraDockLeavesNoDanglingDock();
    void preferencesHexPairsUpdatesAllHexdumps();
    void preferencesApplySavedDisplayControls();

private:
    MainWindow *main = nullptr;
};

void TestDocking::initTestCase()
{
    main = CutterTest::mainWindow();
    QVERIFY(main);
    QTRY_VERIFY(main->isVisible());
}

/**
 * @brief Holding the Docking.toggle modifier keeps a moved floating dock from docking.
 */
void TestDocking::modifierHeldBlocksDockingWhileMoving()
{
    const Qt::KeyboardModifier modifier =
            Shortcuts()->convertKeyToModifer(Shortcuts()->getKeySequence("Docking.toggle"));
    const Qt::Key key = modifierKey(modifier);
    if (key == Qt::Key_unknown) {
        QSKIP("Docking.toggle is not bound to a modifier key");
    }

    QPointer<QDockWidget> dock = main->addNewMemoryWidget(MemoryWidgetType::Hexdump,
                                                          CutterTest::core()->getOffset(), false);
    const auto closeDock = qScopeGuard([&dock]() {
        if (dock) {
            dock->close();
        }
    });
    dock->setFloating(true);
    QTRY_VERIFY(dock->isFloating() && dock->windowHandle());
    QWindow *window = dock->windowHandle();

    QTest::keyPress(window, key, modifier);
    dock->move(dock->pos() + QPoint(moveStep, moveStep));
    QTRY_COMPARE(dock->allowedAreas(), Qt::NoDockWidgetArea);
    QVERIFY(dock->isFloating());

    QTest::keyRelease(window, key, Qt::NoModifier);
    dock->move(dock->pos() + QPoint(moveStep, moveStep));
    QTRY_COMPARE(dock->allowedAreas(), Qt::AllDockWidgetAreas);
}

/**
 * @brief A closed extra dock is deleted and leaves the main window's dock list.
 *
 * Otherwise the next layout save or switch walks a deleted widget.
 */
void TestDocking::closedExtraDockLeavesNoDanglingDock()
{
    QPointer<MemoryDockWidget> extra = main->addNewMemoryWidget(
            MemoryWidgetType::Disassembly, CutterTest::core()->getOffset(), false);
    QVERIFY(extra);
    const QString name = extra->objectName();

    extra->close();
    QTRY_VERIFY2(extra.isNull(), "the closed extra dock was not deleted");

    main->saveSettings();
    auto *defaultLayout = main->findChild<QAction *>("actionDefaultLayout");
    QVERIFY(defaultLayout);
    defaultLayout->trigger();

    QVERIFY(!main->findChild<QDockWidget *>(name));
}

void TestDocking::preferencesHexPairsUpdatesAllHexdumps()
{
    auto *firstDock = CutterTest::findSynchronizedDock<HexdumpWidget>(main);
    QVERIFY(firstDock);
    auto *first = firstDock->findChild<HexWidget *>();
    QVERIFY(first);

    QPointer<MemoryDockWidget> extra = main->addNewMemoryWidget(
            MemoryWidgetType::Hexdump, CutterTest::core()->getOffset(), false);
    QVERIFY(extra);
    const auto closeDock = qScopeGuard([&extra]() {
        if (extra) {
            extra->close();
        }
    });
    auto *second = extra->findChild<HexWidget *>();
    QVERIFY(second);

    first->setFixedLineSize(16);
    second->setFixedLineSize(16);
    const QRect sample(0, 50, 320, 30);
    const QImage before = second->viewport()->grab(sample).toImage();

    PreferencesDialog preferences(main);
    auto *pairsCheckBox = preferences.findChild<QCheckBox *>("hexPairsCheckBox");
    QVERIFY(pairsCheckBox);
    QVERIFY(!pairsCheckBox->isChecked());

    pairsCheckBox->setChecked(true);
    QVERIFY(CutterTest::core()->getConfigb("hex.pairs"));
    const QImage paired = second->viewport()->grab(sample).toImage();
    QVERIFY(before != paired);

    pairsCheckBox->setChecked(false);
    QVERIFY(!CutterTest::core()->getConfigb("hex.pairs"));
    QCOMPARE(second->viewport()->grab(sample).toImage(), before);

    CutterTest::core()->setConfig("hex.pairs", true);
    QVERIFY(pairsCheckBox->isChecked());
    QCOMPARE(second->viewport()->grab(sample).toImage(), paired);
    CutterTest::core()->setConfig("hex.pairs", false);
    QVERIFY(!pairsCheckBox->isChecked());

    CutterTest::core()->setConfig("hex.pairs", QVariant(QStringLiteral("true")));
    QVERIFY(pairsCheckBox->isChecked());
    QCOMPARE(second->viewport()->grab(sample).toImage(), paired);
    CutterTest::core()->setConfig("hex.pairs", QVariant(QStringLiteral("false")));
    QVERIFY(!pairsCheckBox->isChecked());
}

void TestDocking::preferencesApplySavedDisplayControls()
{
    const bool oldWrap = Config()->getConsoleWrapEnabled();
    const bool oldLegend = Config()->getNavBarLegendEnabled();
    const bool oldRaw = Config()->getShowRawStrings();
    const QString oldLayout = Config()->getFunctionsWidgetLayout();
    const auto restore = qScopeGuard([=]() {
        Config()->setConsoleWrapEnabled(oldWrap);
        Config()->setNavBarLegendEnabled(oldLegend);
        Config()->setShowRawStrings(oldRaw);
        Config()->setFunctionsWidgetLayout(oldLayout);
    });

    PreferencesDialog preferences(main);
    auto *consoleWrap = preferences.findChild<QCheckBox *>("consoleWrapCheckBox");
    auto *navbarLegend = preferences.findChild<QCheckBox *>("navbarLegendCheckBox");
    auto *rawStrings = preferences.findChild<QCheckBox *>("showRawStringsCheckBox");
    auto *functionsLayout = preferences.findChild<QComboBox *>("functionsLayoutComboBox");
    QVERIFY(consoleWrap && navbarLegend && rawStrings && functionsLayout);

    auto *console = main->findChild<QDockWidget *>("ConsoleWidget");
    auto *navbar = main->findChild<VisualNavbar *>();
    auto *functions = main->findChild<FunctionsWidget *>();
    QVERIFY(console && navbar && functions);
    auto *output = console->findChild<QPlainTextEdit *>("outputTextEdit");
    auto *navbarView = navbar->findChild<QGraphicsView *>();
    auto *functionsView = functions->findChild<QTreeView *>("treeView");
    QVERIFY(output && navbarView && functionsView);

    consoleWrap->setChecked(!oldWrap);
    QCOMPARE(Config()->getConsoleWrapEnabled(), !oldWrap);
    const auto expectedWrapMode = oldWrap ? QPlainTextEdit::NoWrap : QPlainTextEdit::WidgetWidth;
    QCOMPARE(output->lineWrapMode(), expectedWrapMode);

    navbarLegend->setChecked(!oldLegend);
    QCOMPARE(Config()->getNavBarLegendEnabled(), !oldLegend);
    QCOMPARE(navbarView->maximumHeight(), oldLegend ? 15 : 40);

    rawStrings->setChecked(!oldRaw);
    QCOMPARE(Config()->getShowRawStrings(), !oldRaw);

    functionsLayout->setCurrentIndex(oldLayout == "vertical" ? 0 : 1);
    const QString expectedLayout = oldLayout == "vertical" ? "horizontal" : "vertical";
    QCOMPARE(Config()->getFunctionsWidgetLayout(), expectedLayout);
    QCOMPARE(functionsView->indentation(), oldLayout == "vertical" ? 8 : 20);
}

CUTTER_APP_TEST_MAIN_WITH_FILE(TestDocking, CutterTest::Bins::helloX64())
#include "test_Docking.moc"
