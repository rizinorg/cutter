/**
 * @file test_SectionsWidget.cpp
 * @brief The seek marker in the Raw and Virtual maps of the Sections widget.
 *
 * Covers: SectionsWidget, RawAddrDock, VirtualAddrDock.
 */

#include "TestBins.h"
#include "TestEnv.h"
#include "core/MainWindow.h"
#include "widgets/SectionsWidget.h"

#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QTest>

namespace {

constexpr RVA seekDelta = 0x10;

/**
 * @brief Whether the map shows the seek marker labeled with address.
 */
bool hasMarkerAt(QWidget *dock, RVA address)
{
    const QString label = QString("0x%1").arg(address, 0, 16);
    const QList<QGraphicsItem *> items = dock->findChild<QGraphicsView *>()->items();
    for (QGraphicsItem *item : items) {
        auto *text = qgraphicsitem_cast<QGraphicsTextItem *>(item);
        if (text && text->toPlainText() == label) {
            return true;
        }
    }
    return false;
}

} // namespace

class TestSectionsWidget : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void rawMarkerShowsFileOffset();
    void rawMarkerHiddenWithoutFileData();

private:
    SectionDescription section(const QString &name) const;

    RawAddrDock *rawDock = nullptr;
    VirtualAddrDock *virtualDock = nullptr;
};

void TestSectionsWidget::initTestCase()
{
    MainWindow *main = CutterTest::mainWindow();
    QVERIFY(main);
    auto *widget = main->findChild<SectionsWidget *>();
    QVERIFY(widget);
    widget->show();
    widget->raise();
    rawDock = widget->findChild<RawAddrDock *>();
    virtualDock = widget->findChild<VirtualAddrDock *>();
    QVERIFY(rawDock);
    QVERIFY(virtualDock);
}

SectionDescription TestSectionsWidget::section(const QString &name) const
{
    const QList<SectionDescription> sections = CutterTest::core()->getAllSections();
    for (const SectionDescription &section : sections) {
        if (section.name == name) {
            return section;
        }
    }
    return {};
}

/**
 * @brief The Raw map marks the seek with its file offset, the Virtual map with its address.
 *
 * Regression: both maps used to show the virtual address (#2731).
 */
void TestSectionsWidget::rawMarkerShowsFileOffset()
{
    const SectionDescription data = section(".data");
    QVERIFY(data.size > seekDelta);
    QVERIFY(data.paddr != data.vaddr);

    CutterTest::core()->seek(data.vaddr + seekDelta);
    QTRY_VERIFY(hasMarkerAt(virtualDock, data.vaddr + seekDelta));
    QVERIFY(hasMarkerAt(rawDock, data.paddr + seekDelta));
    QVERIFY(!hasMarkerAt(rawDock, data.vaddr + seekDelta));
}

/**
 * @brief An address in .bss has no file offset, so only the Virtual map marks it.
 */
void TestSectionsWidget::rawMarkerHiddenWithoutFileData()
{
    const SectionDescription bss = section(".bss");
    QVERIFY(bss.vsize > seekDelta);
    QCOMPARE(bss.size, RVA(0));

    CutterTest::core()->seek(bss.vaddr + seekDelta);
    QTRY_VERIFY(hasMarkerAt(virtualDock, bss.vaddr + seekDelta));
    QVERIFY(!hasMarkerAt(rawDock, bss.paddr + seekDelta));
    QVERIFY(!hasMarkerAt(rawDock, bss.vaddr + seekDelta));
}

CUTTER_APP_TEST_MAIN_WITH_FILE(TestSectionsWidget, CutterTest::Bins::coreutilsLs())
#include "test_SectionsWidget.moc"
