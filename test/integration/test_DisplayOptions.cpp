/**
 * @file test_DisplayOptions.cpp
 * @brief Local Hexdump display and shared widget display options.
 */

#include "TestBins.h"
#include "TestEnv.h"
#include "common/Configuration.h"
#include "core/MainWindow.h"
#include "dialogs/preferences/PreferencesDialog.h"
#include "widgets/FunctionsWidget.h"
#include "widgets/HexWidget.h"
#include "widgets/MemoryDockWidget.h"
#include "widgets/StringsWidget.h"
#include "widgets/VisualNavbar.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsView>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScopeGuard>
#include <QTest>
#include <QTreeView>

namespace {
QAction *actionNamed(QObject *owner, const QString &name)
{
    for (auto *action : owner->findChildren<QAction *>()) {
        if (action->text() == name) {
            return action;
        }
    }
    return nullptr;
}
} // namespace

class TestDisplayOptions : public QObject
{
    Q_OBJECT

private slots:
    void hexdumpPairsStayLocal();
    void functionsMenuChangesEveryFunctionsWidget();
    void rawStringsCheckboxTracksPreferencesSetting();
    void preferencesApplySavedDisplayControls();
};

void TestDisplayOptions::hexdumpPairsStayLocal()
{
    auto *main = CutterTest::mainWindow();
    QVERIFY(main);
    auto *firstDock = main->addNewMemoryWidget(MemoryWidgetType::Hexdump,
                                               CutterTest::core()->getOffset(), false);
    auto *secondDock = main->addNewMemoryWidget(MemoryWidgetType::Hexdump,
                                                CutterTest::core()->getOffset(), false);
    QVERIFY(firstDock);
    QVERIFY(secondDock);
    const auto closeDocks = qScopeGuard([&]() {
        firstDock->close();
        secondDock->close();
    });

    auto *first = firstDock->findChild<HexWidget *>();
    auto *second = secondDock->findChild<HexWidget *>();
    QVERIFY(first);
    QVERIFY(second);
    auto *firstPairs = actionNamed(first, "Bytes as pairs");
    auto *secondPairs = actionNamed(second, "Bytes as pairs");
    QVERIFY(firstPairs);
    QVERIFY(secondPairs);
    QVERIFY(firstPairs->isEnabled());
    QVERIFY(secondPairs->isEnabled());
    QVERIFY(!firstPairs->isChecked());
    QVERIFY(!secondPairs->isChecked());
    QVERIFY(!CutterTest::core()->getConfigb("hex.pairs"));
    QCOMPARE(first->getItemGroupSize(), 1);
    QCOMPARE(second->getItemGroupSize(), 1);

    firstPairs->trigger();
    QVERIFY(firstPairs->isChecked());
    QVERIFY(!secondPairs->isChecked());
    QVERIFY(!CutterTest::core()->getConfigb("hex.pairs"));
    QCOMPARE(first->getItemGroupSize(), 2);
    QCOMPARE(second->getItemGroupSize(), 1);
    first->setItemFormat(HexWidget::ItemFormatOct);
    QVERIFY(!firstPairs->isEnabled());
    QVERIFY(firstPairs->isChecked());
    QCOMPARE(first->getItemGroupSize(), 1);
    first->setItemFormat(HexWidget::ItemFormatHex);
    QVERIFY(firstPairs->isEnabled());
    QVERIFY(firstPairs->isChecked());
    QCOMPARE(first->getItemGroupSize(), 2);
}

void TestDisplayOptions::functionsMenuChangesEveryFunctionsWidget()
{
    auto *main = CutterTest::mainWindow();
    auto *first = main->findChild<FunctionsWidget *>();
    QVERIFY(first);
    const QString oldLayout = Config()->getFunctionsWidgetLayout();
    const auto restore = qScopeGuard([&]() { Config()->setFunctionsWidgetLayout(oldLayout); });
    Config()->setFunctionsWidgetLayout("horizontal");

    FunctionsWidget second(main);
    auto *vertical = actionNamed(first, "Vertical");
    QVERIFY(vertical);
    bool actionInMenu = false;
    for (auto *menu : first->findChildren<QMenu *>()) {
        if (menu->actions().contains(vertical)) {
            actionInMenu = true;
            break;
        }
    }
    QVERIFY(actionInMenu);
    auto *firstTree = first->findChild<QTreeView *>();
    auto *secondTree = second.findChild<QTreeView *>();
    QVERIFY(firstTree);
    QVERIFY(secondTree);
    QCOMPARE(secondTree->indentation(), 8);

    vertical->trigger();
    QCOMPARE(Config()->getFunctionsWidgetLayout(), QString("vertical"));
    QCOMPARE(firstTree->indentation(), 20);
    QCOMPARE(secondTree->indentation(), 20);
    QVERIFY(actionNamed(&second, "Vertical")->isChecked());
}

void TestDisplayOptions::rawStringsCheckboxTracksPreferencesSetting()
{
    auto *strings = CutterTest::mainWindow()->findChild<StringsWidget *>();
    QVERIFY(strings);
    auto *checkbox = strings->findChild<QCheckBox *>("rawStringsCheckBox");
    QVERIFY(checkbox);
    const bool original = Config()->getShowRawStrings();
    const auto restore = qScopeGuard([&]() { Config()->setShowRawStrings(original); });

    checkbox->setChecked(!original);
    QCOMPARE(Config()->getShowRawStrings(), !original);
    Config()->setShowRawStrings(original);
    QCOMPARE(checkbox->isChecked(), original);
}

void TestDisplayOptions::preferencesApplySavedDisplayControls()
{
    auto *main = CutterTest::mainWindow();
    const bool oldWrap = Config()->getConsoleWrapEnabled();
    const bool oldLegend = Config()->getNavBarLegendEnabled();
    const bool oldRaw = Config()->getShowRawStrings();
    const QString oldLayout = Config()->getFunctionsWidgetLayout();
    const auto restore = qScopeGuard([&]() {
        Config()->setConsoleWrapEnabled(oldWrap);
        Config()->setNavBarLegendEnabled(oldLegend);
        Config()->setShowRawStrings(oldRaw);
        Config()->setFunctionsWidgetLayout(oldLayout);
    });

    PreferencesDialog preferences(main);
    auto *wrap = preferences.findChild<QCheckBox *>("consoleWrapCheckBox");
    auto *legend = preferences.findChild<QCheckBox *>("navbarLegendCheckBox");
    auto *raw = preferences.findChild<QCheckBox *>("showRawStringsCheckBox");
    auto *layout = preferences.findChild<QComboBox *>("functionsLayoutComboBox");
    QVERIFY(wrap && legend && raw && layout);

    auto *console = main->findChild<QDockWidget *>("ConsoleWidget");
    auto *navbar = main->findChild<VisualNavbar *>();
    auto *functions = main->findChild<FunctionsWidget *>();
    QVERIFY(console && navbar && functions);
    auto *output = console->findChild<QPlainTextEdit *>("outputTextEdit");
    auto *navbarView = navbar->findChild<QGraphicsView *>();
    auto *functionsView = functions->findChild<QTreeView *>("treeView");
    QVERIFY(output && navbarView && functionsView);

    wrap->setChecked(!oldWrap);
    QCOMPARE(output->lineWrapMode(),
             oldWrap ? QPlainTextEdit::NoWrap : QPlainTextEdit::WidgetWidth);
    legend->setChecked(!oldLegend);
    QCOMPARE(navbarView->maximumHeight(), oldLegend ? 15 : 40);
    raw->setChecked(!oldRaw);
    QCOMPARE(Config()->getShowRawStrings(), !oldRaw);
    layout->setCurrentIndex(oldLayout == "vertical" ? 0 : 1);
    QCOMPARE(functionsView->indentation(), oldLayout == "vertical" ? 8 : 20);

    Config()->setConsoleWrapEnabled(oldWrap);
    Config()->setNavBarLegendEnabled(oldLegend);
    Config()->setShowRawStrings(oldRaw);
    Config()->setFunctionsWidgetLayout(oldLayout);
    QCOMPARE(wrap->isChecked(), oldWrap);
    QCOMPARE(legend->isChecked(), oldLegend);
    QCOMPARE(raw->isChecked(), oldRaw);
    QCOMPARE(layout->currentData().toString(),
             oldLayout == "vertical" ? QString("vertical") : QString("horizontal"));
}

CUTTER_APP_TEST_MAIN_WITH_FILE(TestDisplayOptions, CutterTest::Bins::helloX64())
#include "test_DisplayOptions.moc"
