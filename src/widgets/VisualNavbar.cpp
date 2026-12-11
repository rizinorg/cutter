#include "VisualNavbar.h"

#include "common/Configuration.h"
#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "core/sessions/Session.h"

#include <QComboBox>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QToolTip>

#include <array>
#include <cmath>

namespace {
const int navbarHeight = 15;
const int legendHeight = 25;
const int totalHeight = navbarHeight + legendHeight;

const int legendBoxSize = 16;
const int legendBoxYOffset = 7; // Relative to navbar bottom
const int legendTextXOffset = 17;
const int legendTextYOffset = -5;
const int legendItemSpacing = 30;
}

VisualNavbar::VisualNavbar(Session *session, MainWindow *main, QWidget *parent)
    : QToolBar(main),
      graphicsView(new QGraphicsView),
      graphicsScene(new QGraphicsScene(this)),
      seekGraphicsItem(nullptr),
      pcGraphicsItem(nullptr),
      legendItem(nullptr),
      main(main),
      session(session),
      blockTooltip(false)
{
    Q_UNUSED(parent);

    setObjectName("visualNavbar");
    setWindowTitle(tr("Visual navigation bar"));
    //    setMovable(false);
    setContentsMargins(0, 0, 0, 0);
    // If line below is used, with the dark theme the paintEvent is not called
    // and the result is wrong. Something to do with overwriting the style sheet :/
    // setStyleSheet("QToolBar { border: 0px; border-bottom: 0px; border-top: 0px; border-width:
    // 0px;}");

    /*
    QComboBox *addsCombo = new QComboBox();
    addsCombo->addItem("");
    addsCombo->addItem("Entry points");
    addsCombo->addItem("Marks");
    */
    addWidget(this->graphicsView);
    // addWidget(addsCombo);

    session->connect(&RizinWrapper::seekChanged, this, &VisualNavbar::onSeekChanged);
    session->connect(&RizinWrapper::registersChanged, this, &VisualNavbar::drawPCCursor);
    session->connect(&Session::refreshAll, this, &VisualNavbar::fetchAndPaintData);
    session->connect(&RizinWrapper::functionsChanged, this, &VisualNavbar::fetchAndPaintData);
    session->connect(&RizinWrapper::flagsChanged, this, &VisualNavbar::fetchAndPaintData);
    session->connect(&RizinWrapper::globalVarsChanged, this, &VisualNavbar::fetchAndPaintData);
    connect(Config(), &Configuration::navBarLegendChanged, this, &VisualNavbar::setLegendVisible);

    const QBrush bg = QBrush(QColor(74, 74, 74));

    graphicsScene->setBackgroundBrush(bg);

    this->graphicsView->setAlignment(Qt::AlignLeft);

    const bool legendEnabled = Config()->getNavBarLegendEnabled();
    const int initialHeight = legendEnabled ? totalHeight : navbarHeight;
    this->graphicsView->setMinimumHeight(initialHeight);
    this->graphicsView->setMaximumHeight(initialHeight);

    this->graphicsView->setFrameShape(QFrame::NoFrame);
    this->graphicsView->setRenderHints({});
    this->graphicsView->setScene(graphicsScene);
    this->graphicsView->setRenderHints(QPainter::Antialiasing);
    this->graphicsView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    this->graphicsView->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // So the graphicsView doesn't intercept mouse events.
    this->graphicsView->setEnabled(false);
    this->graphicsView->installEventFilter(this);
    this->graphicsView->setMouseTracking(true);
    setMouseTracking(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, &VisualNavbar::showLegendContextMenu);
}

void VisualNavbar::showLegendContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    qhelpers::addGlobalSection(&menu);
    qhelpers::addGlobalToggle(&menu, tr("Show Legend"), Config()->getNavBarLegendEnabled(),
                              &Configuration::setNavBarLegendEnabled,
                              &Configuration::navBarLegendChanged);
    menu.exec(mapToGlobal(pos));
}

unsigned int nextPow2(unsigned int n)
{
    unsigned int b = 0;
    while (n) {
        n >>= 1;
        b++;
    }
    return (1u << b);
}

void VisualNavbar::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    const QPainter painter(this);

    auto w = static_cast<unsigned int>(width());
    bool fetch = false;
    if (statsWidth < w) {
        statsWidth = nextPow2(w);
        fetch = true;
    } else if (statsWidth > w * 4) {
        statsWidth = statsWidth > 0 ? statsWidth / 2 : 0;
        fetch = true;
    }

    if (fetch) {
        fetchAndPaintData();
    } else if (previousWidth != w) {
        this->previousWidth = w;
        updateGraphicsScene();
    }
}

void VisualNavbar::fetchAndPaintData()
{
    fetchStats();
    updateGraphicsScene();
}

void VisualNavbar::fetchStats()
{
    static const ut64 blocksCount = 2048;

    auto rizin = session->lock();
    RzCore *core = rizin.core();
    stats.reset(nullptr);
    auto list =
            fromOwned(rz_core_get_boundaries_select(core, "search.from", "search.to", "search.in"));
    if (!list) {
        return;
    }
    RzListIter *iter;
    RzIOMap *map;
    ut64 from = UT64_MAX;
    ut64 to = 0;
    CutterRzListForeach (list.get(), iter, RzIOMap, map) {
        const ut64 f = rz_itv_begin(map->itv);
        const ut64 t = rz_itv_end(map->itv);
        if (f < from) {
            from = f;
        }
        if (t > to) {
            to = t;
        }
    }
    to--; // rz_core_analysis_get_stats takes inclusive ranges
    if (to < from) {
        return;
    }
    stats.reset(
            rz_core_analysis_get_stats(core, from, to, RZ_MAX(1, (to + 1 - from) / blocksCount)));
}

enum class DataType : ut8 { Signature, Code, Data, String, Import, Symbol, Unexplored, Count };

void VisualNavbar::updateGraphicsScene()
{
    const bool legendVisible = Config()->getNavBarLegendEnabled();
    graphicsScene->clear();
    xToAddress.clear();
    seekGraphicsItem = nullptr;
    pcGraphicsItem = nullptr;
    legendItem = nullptr;
    graphicsScene->setBackgroundBrush(QBrush(Config()->getColor("gui.navbar.unexplored")));

    if (!stats) {
        return;
    }

    const int w = graphicsView->width();

    const RVA totalSize = stats->to - stats->from + 1;
    const RVA beginAddr = stats->from;

    const double widthPerByte = (double)w
            / (double)(totalSize ? totalSize : pow(2.0, 64.0)); // account for overflow on 2^64
    auto xFromAddr = [widthPerByte, beginAddr](RVA addr) -> double {
        return (addr - beginAddr) * widthPerByte;
    };

    std::array<QBrush, static_cast<int>(DataType::Count)> dataTypeBrushes;
    dataTypeBrushes[static_cast<int>(DataType::Signature)] =
            QBrush(Config()->getColor("gui.navbar.signature"));
    dataTypeBrushes[static_cast<int>(DataType::Code)] =
            QBrush(Config()->getColor("gui.navbar.code"));
    dataTypeBrushes[static_cast<int>(DataType::Data)] =
            QBrush(Config()->getColor("gui.navbar.data"));
    dataTypeBrushes[static_cast<int>(DataType::String)] =
            QBrush(Config()->getColor("gui.navbar.str"));
    dataTypeBrushes[static_cast<int>(DataType::Import)] =
            QBrush(Config()->getColor("gui.navbar.import"));
    dataTypeBrushes[static_cast<int>(DataType::Symbol)] =
            QBrush(Config()->getColor("gui.navbar.sym"));
    dataTypeBrushes[static_cast<int>(DataType::Unexplored)] =
            QBrush(Config()->getColor("gui.navbar.unexplored"));

    DataType lastDataType = DataType::Unexplored;
    QGraphicsRectItem *dataItem = nullptr;
    QRectF dataItemRect(0.0, 0.0, 0.0, (double)navbarHeight);
    for (size_t i = 0; i < rz_vector_len(&stats->blocks); i++) {
        const auto *block =
                reinterpret_cast<RzCoreAnalysisStatsItem *>(rz_vector_index_ptr(&stats->blocks, i));
        const ut64 from = rz_core_analysis_stats_get_block_from(stats.get(), i);
        const ut64 to = rz_core_analysis_stats_get_block_to(stats.get(), i) + 1;
        // Keep track of where which memory segment is mapped so we are able to convert from
        // address to X coordinate and vice versa.
        XToAddress x2a;
        x2a.xStart = xFromAddr(from);
        x2a.xEnd = xFromAddr(to);
        x2a.addressFrom = from;
        x2a.addressTo = to;
        xToAddress.append(x2a);

        DataType dataType;
        if (block->signatures) {
            dataType = DataType::Signature;
        } else if (block->imports) {
            dataType = DataType::Import;
        } else if (block->functions) {
            dataType = DataType::Code;
        } else if (block->strings) {
            dataType = DataType::String;
        } else if (block->symbols) {
            dataType = DataType::Symbol;
        } else if (block->in_functions) {
            dataType = DataType::Code;
        } else if (block->perm & RZ_PERM_RW && !(block->perm & RZ_PERM_X)) {
            dataType = DataType::Data;
        } else {
            lastDataType = DataType::Unexplored;
            continue;
        }

        if (dataType == lastDataType) {
            const double r = xFromAddr(to);
            if (r > dataItemRect.right()) {
                dataItemRect.setRight(r);
                dataItem->setRect(dataItemRect);
            }
            dataItem->setRect(dataItemRect);
            continue;
        }

        dataItemRect.setX(xFromAddr(from));
        dataItemRect.setRight(xFromAddr(to));

        dataItem = new QGraphicsRectItem(dataItemRect);
        dataItem->setPen(Qt::NoPen);
        dataItem->setBrush(dataTypeBrushes[static_cast<int>(dataType)]);
        graphicsScene->addItem(dataItem);

        lastDataType = dataType;
    }

    drawSeekCursor();

    legendItem = new QGraphicsItemGroup();

    const QColor themeBg = Config()->windowColorIsDark() ? palette().color(QPalette::Window)
                                                         : Config()->getColor("gui.background");

    auto *lBg = new QGraphicsRectItem(0, navbarHeight, w, legendHeight);
    lBg->setBrush(themeBg);
    lBg->setPen(Qt::NoPen);
    legendItem->addToGroup(lBg);

    struct LegendPart
    {
        QString name;
        QBrush brush;
    };
    const QList<LegendPart> parts = {
        { tr("Signatures"), dataTypeBrushes[static_cast<int>(DataType::Signature)] },
        { tr("Code"), dataTypeBrushes[static_cast<int>(DataType::Code)] },
        { tr("Data"), dataTypeBrushes[static_cast<int>(DataType::Data)] },
        { tr("Strings"), dataTypeBrushes[static_cast<int>(DataType::String)] },
        { tr("Imports"), dataTypeBrushes[static_cast<int>(DataType::Import)] },
        { tr("Symbols"), dataTypeBrushes[static_cast<int>(DataType::Symbol)] },
        { tr("Unexplored"), dataTypeBrushes[static_cast<int>(DataType::Unexplored)] }
    };

    qreal curX = 10;
    const qreal legY = navbarHeight + legendBoxYOffset;
    for (const auto &p : parts) {
        auto *r = new QGraphicsRectItem(curX, legY, legendBoxSize, legendBoxSize);
        r->setBrush(p.brush);
        r->setPen(QPen(Qt::black, 0.5));
        legendItem->addToGroup(r);

        auto *t = new QGraphicsTextItem(p.name);
        t->setPos(curX + legendTextXOffset, legY + legendTextYOffset);
        legendItem->addToGroup(t);
        curX += t->boundingRect().width() + legendItemSpacing;
    }

    graphicsScene->addItem(legendItem);
    legendItem->setVisible(legendVisible);
    graphicsScene->setSceneRect(0, 0, w, legendVisible ? totalHeight : navbarHeight);
}

void VisualNavbar::drawCursor(RVA addr, QColor color, QGraphicsRectItem *&graphicsItem)
{
    const double cursorX = addressToLocalX(addr);
    if (graphicsItem != nullptr) {
        graphicsScene->removeItem(graphicsItem);
        delete graphicsItem;
        graphicsItem = nullptr;
    }
    if (std::isnan(cursorX)) {
        return;
    }
    // Subtract 1 so the 2px wide cursor is centered
    graphicsItem = new QGraphicsRectItem(cursorX - 1, 0, 2, navbarHeight);
    graphicsItem->setPen(Qt::NoPen);
    graphicsItem->setBrush(QBrush(color));
    graphicsScene->addItem(graphicsItem);
}

void VisualNavbar::drawPCCursor()
{
    drawCursor(LOCK(session, { return rizin->getProgramCounterValue(); }),
               Config()->getColor("gui.navbar.pc"), pcGraphicsItem);
}

void VisualNavbar::drawSeekCursor()
{
    drawCursor(LOCK(session, { return rizin->getOffset(); }), Config()->getColor("gui.navbar.seek"),
               seekGraphicsItem);
}

void VisualNavbar::onSeekChanged(RVA addr)
{
    Q_UNUSED(addr);
    // Update cursor
    this->drawSeekCursor();
}

bool VisualNavbar::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        const QPoint scenePos = mouseEvent->pos();

        if (scenePos.y() <= navbarHeight) {
            isDraggable = true;
            handleMouseAction(mouseEvent, scenePos);
            return true;
        }
        isDraggable = false;
        break;
    }
    case QEvent::MouseMove: {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        const QPoint scenePos = mouseEvent->pos();

        if ((mouseEvent->buttons() & Qt::LeftButton && isDraggable)
            || scenePos.y() <= navbarHeight) {
            handleMouseAction(mouseEvent, scenePos);
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    default:
        break;
    }

    return QToolBar::eventFilter(watched, event);
}

void VisualNavbar::handleMouseAction(QMouseEvent *event, const QPoint &scenePos)
{
    if (blockTooltip) {
        return;
    }

    const qreal x = scenePos.x();
    const RVA address = localXToAddress(x);
    if (address != RVA_INVALID) {
        auto tooltipPos = qhelpers::mouseEventGlobalPos(event);
        blockTooltip = true; // on Haiku, the below call sometimes triggers another mouseMoveEvent,
                             // causing infinite recursion
        QToolTip::showText(tooltipPos, toolTipForAddress(address), this, this->rect());
        blockTooltip = false;
        if (event->buttons() & Qt::LeftButton) {
            event->accept();
            LOCK(session, { rizin->seek(address); });
        }
    }
}

RVA VisualNavbar::localXToAddress(double x)
{
    for (const XToAddress &x2a : std::as_const(xToAddress)) {
        if ((x2a.xStart <= x) && (x <= x2a.xEnd)) {
            const double offset = (x - x2a.xStart) / (x2a.xEnd - x2a.xStart);
            const double size = x2a.addressTo - x2a.addressFrom;
            return x2a.addressFrom + (offset * size);
        }
    }
    return RVA_INVALID;
}

double VisualNavbar::addressToLocalX(RVA address)
{
    for (const XToAddress &x2a : std::as_const(xToAddress)) {
        if ((x2a.addressFrom <= address) && (address < x2a.addressTo)) {
            const double offset =
                    (double)(address - x2a.addressFrom) / (double)(x2a.addressTo - x2a.addressFrom);
            const double size = x2a.xEnd - x2a.xStart;
            return x2a.xStart + (offset * size);
        }
    }
    return nan("");
}

QList<QString> VisualNavbar::sectionsForAddress(RVA address)
{
    QList<QString> ret;
    const QList<SectionDescription> sections = LOCK(session, { return rizin->getAllSections(); });
    for (const SectionDescription &section : sections) {
        if (address >= section.vaddr && address < section.vaddr + section.vsize) {
            ret << section.name;
        }
    }
    return ret;
}

QString VisualNavbar::toolTipForAddress(RVA address)
{
    QString ret = tr("Address: %1").arg(rzAddressString(address));

    // Don't append sections when a debug task is in progress to avoid freezing the interface
    if (session->debug()->isDebugTaskInProgress()) {
        return ret;
    }

    auto sections = sectionsForAddress(address);
    if (sections.count()) {
        ret += "\n" + tr("Sections: \n");
        bool first = true;
        for (const QString &section : std::as_const(sections)) {
            if (!first) {
                ret.append(QLatin1Char('\n'));
            } else {
                first = false;
            }
            ret += "  " + section;
        }
    }
    return ret;
}

void VisualNavbar::setLegendVisible(bool visible)
{
    const int height = visible ? totalHeight : navbarHeight;
    graphicsView->setMinimumHeight(height);
    graphicsView->setMaximumHeight(height);

    // Force the layout to realize the height change
    // Without this navbar jumps slightly down and then back up, when hiding legend
    graphicsView->updateGeometry();
    if (layout()) {
        layout()->activate();
    }

    updateGraphicsScene();
}
