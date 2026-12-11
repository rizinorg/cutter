#include "SectionsWidget.h"

#include "QuickFilterView.h"
#include "common/Configuration.h"
#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "ui_ListDockWidget.h"

#include <QGraphicsSceneMouseEvent>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QShortcut>
#include <QToolTip>
#include <QVBoxLayout>

SectionsModel::SectionsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int SectionsModel::rowCount(const QModelIndex &) const
{
    return sections.count();
}

int SectionsModel::columnCount(const QModelIndex &) const
{
    return SectionsModel::ColumnCount;
}

QVariant SectionsModel::data(const QModelIndex &index, int role) const
{
    // TODO: create unique colors, e. g. use HSV color space and rotate in H for 360/size
    static const QList<QColor> colors = {
        QColor(26, 188, 156), // TURQUOISE
        QColor(46, 204, 113), // EMERALD
        QColor(52, 152, 219), // PETER RIVER
        QColor(155, 89, 182), // AMETHYST
        QColor(52, 73, 94), // WET ASPHALT
        QColor(241, 196, 15), // SUN FLOWER
        QColor(230, 126, 34), // CARROT
        QColor(231, 76, 60), // ALIZARIN
        QColor(236, 240, 241), // CLOUDS
        QColor(189, 195, 199), // SILVER
        QColor(149, 165, 166) // CONCRETE
    };

    if (index.row() >= sections.count()) {
        return QVariant();
    }

    const SectionDescription &section = sections.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case SectionsModel::NameColumn:
            return section.name;
        case SectionsModel::SizeColumn:
            return rzSizeString(section.size);
        case SectionsModel::AddressColumn:
            return rzAddressString(section.vaddr);
        case SectionsModel::EndAddressColumn:
            return rzAddressString(section.vaddr + section.vsize);
        case SectionsModel::VirtualSizeColumn:
            return rzSizeString(section.vsize);
        case SectionsModel::PermissionsColumn:
            return section.perm;
        case SectionsModel::EntropyColumn:
            return section.entropy;
        case SectionsModel::CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(section.vaddr); });
        default:
            return QVariant();
        }
    case Qt::DecorationRole:
        if (index.column() == 0) {
            return colors[index.row() % colors.size()];
        }
        return QVariant();
    case SectionsModel::SectionDescriptionRole:
        return QVariant::fromValue(section);
    default:
        return QVariant();
    }
}

QVariant SectionsModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case SectionsModel::NameColumn:
            return tr("Name");
        case SectionsModel::SizeColumn:
            return tr("Size");
        case SectionsModel::AddressColumn:
            return tr("Address");
        case SectionsModel::EndAddressColumn:
            return tr("End Address");
        case SectionsModel::VirtualSizeColumn:
            return tr("Virtual Size");
        case SectionsModel::PermissionsColumn:
            return tr("Permissions");
        case SectionsModel::EntropyColumn:
            return tr("Entropy");
        case SectionsModel::CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA SectionsModel::address(const QModelIndex &index) const
{
    const SectionDescription &section = sections.at(index.row());
    return section.vaddr;
}

QString SectionsModel::name(const QModelIndex &index) const
{
    const SectionDescription &section = sections.at(index.row());
    return section.name;
}

SectionsProxyModel::SectionsProxyModel(Session *session, SectionsModel *sourceModel,
                                       QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent), session(session)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

bool SectionsProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    auto leftSection = left.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>();
    auto rightSection =
            right.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>();

    switch (left.column()) {
    default:
    case SectionsModel::NameColumn:
        return leftSection.name < rightSection.name;
    case SectionsModel::SizeColumn:
        return leftSection.size < rightSection.size;
    case SectionsModel::AddressColumn:
    case SectionsModel::EndAddressColumn:
        if (leftSection.vaddr != rightSection.vaddr) {
            return leftSection.vaddr < rightSection.vaddr;
        }
        return leftSection.vsize < rightSection.vsize;
    case SectionsModel::VirtualSizeColumn:
        return leftSection.vsize < rightSection.vsize;
    case SectionsModel::PermissionsColumn:
        return leftSection.perm < rightSection.perm;
    case SectionsModel::EntropyColumn:
        return leftSection.entropy < rightSection.entropy;
    case SectionsModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftSection.vaddr) < rizin->getCommentAt(rightSection.vaddr);
        });
    }
}

SectionsWidget::SectionsWidget(Session *session, MainWindow *main)
    : ListDockWidget(session, main),
      sectionsRefreshDeferrer(createRefreshDeferrer([this]() { refreshSections(); })),
      dockRefreshDeferrer(createRefreshDeferrer([this]() { refreshDocks(); }))
{
    setObjectName("SectionsWidget");
    setWindowTitle(tr("Sections"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    initSectionsTable();
    initQuickFilter();
    initAddrMapDocks();
    initConnects();
}

SectionsWidget::~SectionsWidget() = default;

void SectionsWidget::initSectionsTable()
{
    sectionsModel = new SectionsModel(session, this);
    proxyModel = new SectionsProxyModel(session, sectionsModel, this);
    setModels(proxyModel);

    ui->treeView->sortByColumn(SectionsModel::AddressColumn, Qt::AscendingOrder);
}

void SectionsWidget::initQuickFilter()
{
    ui->quickFilterView->closeFilter();
}

void SectionsWidget::initAddrMapDocks()
{
    QVBoxLayout *layout = ui->verticalLayout;

    rawAddrDock = new RawAddrDock(session, sectionsModel, this);
    virtualAddrDock = new VirtualAddrDock(session, sectionsModel, this);
    addrDockWidget = new QWidget();
    auto *addrDockLayout = new QHBoxLayout();
    addrDockLayout->addWidget(rawAddrDock);
    addrDockLayout->addWidget(virtualAddrDock);
    addrDockWidget->setLayout(addrDockLayout);
    layout->addWidget(addrDockWidget);

    QPixmap map(":/img/icons/previous.svg");
    QTransform transform;
    transform = transform.rotate(90);
    map = map.transformed(transform);
    QIcon icon;
    icon.addPixmap(map);

    toggleButton = new QToolButton;
    toggleButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    toggleButton->setFixedHeight(30);
    toggleButton->setIcon(icon);
    toggleButton->setIconSize(QSize(16, 12));
    toggleButton->setAutoRaise(true);
    toggleButton->setArrowType(Qt::NoArrow);
    toggleButton->hide();
    layout->addWidget(toggleButton);
}

void SectionsWidget::initConnects()
{
    session->connect(&Session::refreshAll, this, &SectionsWidget::refreshSections);
    session->connect(&DebugController::codeRebased, this, &SectionsWidget::refreshSections);
    connect(this, &QDockWidget::visibilityChanged, this, [=, this](bool visibility) {
        if (visibility) {
            refreshSections();
        }
    });
    session->connect(&RizinWrapper::seekChanged, this, &SectionsWidget::refreshDocks);
    connect(Config(), &Configuration::colorsUpdated, this, &SectionsWidget::refreshSections);
    connect(toggleButton, &QToolButton::clicked, this, [=, this] {
        toggleButton->hide();
        addrDockWidget->show();
        virtualAddrDock->show();
    });
    connect(virtualAddrDock, &QDockWidget::visibilityChanged, this, [=, this](bool visibility) {
        if (!visibility) {
            updateToggle();
        }
    });
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(sectionsModel, SectionsModel::CommentColumn);
    });
}

void SectionsWidget::refreshSections()
{
    if (!sectionsRefreshDeferrer->attemptRefresh(nullptr)
        || session->debug()->isDebugTaskInProgress()) {
        return;
    }
    sectionsModel->beginResetModel();
    sectionsModel->sections = LOCK(session, { return rizin->getAllSections(); });
    sectionsModel->endResetModel();
    qhelpers::adjustColumns(ui->treeView, SectionsModel::ColumnCount, 0);
    refreshDocks();
}

void SectionsWidget::refreshDocks()
{
    if (!dockRefreshDeferrer->attemptRefresh(nullptr)) {
        return;
    }
    rawAddrDock->updateDock();
    virtualAddrDock->updateDock();
    drawIndicatorOnAddrDocks();
}

void SectionsWidget::drawIndicatorOnAddrDocks()
{
    const RVA offset = LOCK(session, { return rizin->getOffset(); });
    for (int i = 0; i != virtualAddrDock->proxyModel->rowCount(); i++) {
        const QModelIndex idx = virtualAddrDock->proxyModel->index(i, 0);
        const RVA vaddr =
                idx.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>().vaddr;
        const int vsize =
                idx.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>().vsize;
        const RVA end = vaddr + vsize;
        if (offset < end) {
            const QString name = idx.data(SectionsModel::SectionDescriptionRole)
                                         .value<SectionDescription>()
                                         .name;
            float ratio = 0;
            if (vsize > 0 && offset > vaddr) {
                ratio = (float)(offset - vaddr) / (float)vsize;
            }
            rawAddrDock->drawIndicator(name, ratio);
            virtualAddrDock->drawIndicator(name, ratio);
            return;
        }
    }
}

void SectionsWidget::resizeEvent(QResizeEvent *event)
{
    CutterDockWidget::resizeEvent(event);
    refreshDocks();
}

void SectionsWidget::updateToggle()
{
    if (!virtualAddrDock->isVisible()) {
        addrDockWidget->hide();
        toggleButton->show();
    }
}

AbstractAddrDock::AbstractAddrDock(Session *session, SectionsModel *model, QWidget *parent)
    : QDockWidget(parent),
      indicatorHeight(5),
      indicatorParamPosY(20),
      heightThreshold(30),
      heightDivisor(1000),
      rectOffset(100),
      rectWidthMin(80),
      rectWidthMax(400),
      addrDockScene(new AddrDockScene(session, this)),
      graphicsView(new QGraphicsView(this)),
      proxyModel(new SectionsProxyModel(session, model, this)),
      session(session)
{
    graphicsView->setScene(addrDockScene);
    setWidget(graphicsView);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    setWidget(graphicsView);

    indicatorColor = ConfigColor("gui.navbar.seek");
    textColor = ConfigColor("gui.dataoffset");
}

AbstractAddrDock::~AbstractAddrDock() {}

void AbstractAddrDock::updateDock()
{
    addrDockScene->clear();

    const QBrush bg = QBrush(ConfigColor("gui.background"));
    addrDockScene->setBackgroundBrush(bg);

    textColor = ConfigColor("gui.dataoffset");

    int y = 0;
    const int validMinSize = getValidMinSize();
    const int rectWidth = getRectWidth();
    proxyModel->sort(SectionsModel::AddressColumn, Qt::AscendingOrder);
    for (int i = 0; i < proxyModel->rowCount(); ++i) {
        const QModelIndex idx = proxyModel->index(i, 0);
        auto desc = idx.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>();

        const QString name = desc.name;

        addrDockScene->seekAddrMap[name] = desc.vaddr;
        addrDockScene->seekAddrSizeMap[name] = desc.vsize;

        const RVA addr = getAddressOfSection(desc);
        const RVA size = getSizeOfSection(desc);
        addrDockScene->nameAddrMap[name] = addr;
        addrDockScene->nameAddrSizeMap[name] = size;

        const int drawSize = getAdjustedSize(size, validMinSize);

        auto *rect = new QGraphicsRectItem(rectOffset, y, rectWidth, drawSize);
        rect->setBrush(QBrush(idx.data(Qt::DecorationRole).value<QColor>()));
        addrDockScene->addItem(rect);

        addTextItem(textColor, QPoint(0, y), rzAddressString(addr));
        addTextItem(textColor, QPoint(rectOffset, y), rzSizeString(size));
        addTextItem(textColor, QPoint(rectOffset + rectWidth, y), name);

        addrDockScene->namePosYMap[name] = y;
        addrDockScene->nameHeightMap[name] = drawSize;

        y += drawSize;
    }

    graphicsView->setSceneRect(addrDockScene->itemsBoundingRect());
}

void AbstractAddrDock::addTextItem(QColor color, QPoint pos, const QString &string)
{
    auto *text = new QGraphicsTextItem;
    text->setDefaultTextColor(color);
    text->setPos(pos);
    text->setPlainText(string);
    addrDockScene->addItem(text);
}

int AbstractAddrDock::getAdjustedSize(int size, int validMinSize) const
{
    if (size == 0) {
        return size;
    }
    if (size == validMinSize) {
        return heightThreshold;
    }
    float r = (float)size / (float)validMinSize;
    r /= heightDivisor;
    r += 1;
    return heightThreshold * r;
}

int AbstractAddrDock::getRectWidth()
{
    return qBound(rectWidthMin, width() - 300, rectWidthMax);
}

int AbstractAddrDock::getIndicatorWidth()
{
    return getRectWidth() + 200;
}

int AbstractAddrDock::getValidMinSize()
{
    proxyModel->sort(SectionsModel::SizeColumn, Qt::AscendingOrder);
    for (int i = 0; i < proxyModel->rowCount(); i++) {
        const QModelIndex idx = proxyModel->index(i, 0);
        const int size = getSizeOfSection(
                idx.data(SectionsModel::SectionDescriptionRole).value<SectionDescription>());
        if (size > 0) {
            return size;
        }
    }
    return 0;
}

void AbstractAddrDock::drawIndicator(const QString &name, float ratio)
{
    const RVA offset = LOCK(session, { return rizin->getOffset(); });
    const float padding = addrDockScene->nameHeightMap[name] * ratio;
    const int y = addrDockScene->namePosYMap[name] + (int)padding;
    const QColor color = indicatorColor;
    auto *indicator = new QGraphicsRectItem(QRectF(0, y, getIndicatorWidth(), indicatorHeight));
    indicator->setBrush(QBrush(color));
    addrDockScene->addItem(indicator);

    if (!addrDockScene->disableCenterOn) {
        graphicsView->centerOn(indicator);
    }

    addTextItem(color, QPoint(rectOffset + getRectWidth(), y - indicatorParamPosY), name);
    addTextItem(color, QPoint(0, y - indicatorParamPosY), QString("0x%1").arg(offset, 0, 16));
}

AddrDockScene::AddrDockScene(Session *session, QWidget *parent)
    : QGraphicsScene(parent), disableCenterOn(false), session(session)
{
}

AddrDockScene::~AddrDockScene() {}

void AddrDockScene::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    const RVA addr = getAddrFromPos((int)event->scenePos().y(), false);
    if (addr != RVA_INVALID) {
        QToolTip::showText(event->screenPos(), rzAddressString(addr));
        if (event->buttons() & Qt::LeftButton) {
            const RVA seekAddr = getAddrFromPos((int)event->scenePos().y(), true);
            disableCenterOn = true;
            session->seekAndShow(seekAddr);
            disableCenterOn = false;
            return;
        }
    } else {
        QToolTip::hideText();
    }
}

void AddrDockScene::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    mousePressEvent(event);
}

RVA AddrDockScene::getAddrFromPos(int posY, bool seek)
{
    QHash<QString, int>::const_iterator it;
    QHash<QString, RVA> addrMap = seek ? seekAddrMap : nameAddrMap;
    QHash<QString, RVA> addrSizeMap = seek ? seekAddrSizeMap : nameAddrSizeMap;
    for (it = namePosYMap.constBegin(); it != namePosYMap.constEnd(); ++it) {
        const QString &name = it.key();
        const int y = it.value();
        const int h = nameHeightMap[name];
        if (posY >= y && y + h >= posY) {
            if (h == 0) {
                return addrMap[name];
            }
            return addrMap[name] + (float)addrSizeMap[name] * ((float)(posY - y) / (float)h);
        }
    }
    return RVA_INVALID;
}

RawAddrDock::RawAddrDock(Session *session, SectionsModel *model, QWidget *parent)
    : AbstractAddrDock(session, model, parent)
{
    setWindowTitle(tr("Raw"));
    connect(this, &QDockWidget::featuresChanged, this,
            [=, this]() { setFeatures(QDockWidget::NoDockWidgetFeatures); });
}

VirtualAddrDock::VirtualAddrDock(Session *session, SectionsModel *model, QWidget *parent)
    : AbstractAddrDock(session, model, parent)
{
    setWindowTitle(tr("Virtual"));
    connect(this, &QDockWidget::featuresChanged, this,
            [=, this]() { setFeatures(QDockWidget::DockWidgetClosable); });
}

void RawAddrDock::updateDock()
{
    AbstractAddrDock::updateDock();
    setFeatures(QDockWidget::DockWidgetClosable);
}

void VirtualAddrDock::updateDock()
{
    AbstractAddrDock::updateDock();
    setFeatures(QDockWidget::NoDockWidgetFeatures);
}
