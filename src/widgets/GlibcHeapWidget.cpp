#include "GlibcHeapWidget.h"

#include "QHeaderView"
#include "core/MainWindow.h"
#include "dialogs/GlibcHeapInfoDialog.h"
#include "ui_GlibcHeapWidget.h"

#include <dialogs/ArenaInfoDialog.h>
#include <dialogs/GlibcHeapBinsDialog.h>

GlibcHeapWidget::GlibcHeapWidget(Session *session, MainWindow *main, QWidget *parent)
    : QWidget(parent),
      ui(new Ui::GlibcHeapWidget),
      modelHeap(new GlibcHeapModel(session, this)),
      addressableItemContextMenu(session, this, main),
      main(main),
      session(session)
{
    ui->setupUi(this);
    viewHeap = ui->tableView;
    arenaSelectorView = ui->arenaSelector;

    viewHeap->setFont(Config()->getFont());
    viewHeap->setModel(modelHeap);
    viewHeap->verticalHeader()->hide();
    // change the scroll mode to ScrollPerPixel
    viewHeap->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    viewHeap->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    viewHeap->setContextMenuPolicy(Qt::CustomContextMenu);

    chunkInfoAction = new QAction(tr("Detailed Chunk Info"), this);
    binInfoAction = new QAction(tr("Bins Info"), this);

    session->connect(&Session::refreshAll, this, &GlibcHeapWidget::updateContents);
    session->connect(&DebugController::debugTaskStateChanged, this,
                     &GlibcHeapWidget::updateContents);
    connect(viewHeap, &QAbstractItemView::doubleClicked, this, &GlibcHeapWidget::onDoubleClicked);
    connect<void (QComboBox::*)(int)>(arenaSelectorView, &QComboBox::currentIndexChanged, this,
                                      &GlibcHeapWidget::onArenaSelected);
    connect(viewHeap, &QWidget::customContextMenuRequested, this,
            &GlibcHeapWidget::customMenuRequested);
    connect(viewHeap->selectionModel(), &QItemSelectionModel::currentChanged, this,
            &GlibcHeapWidget::onCurrentChanged);
    connect(chunkInfoAction, &QAction::triggered, this, &GlibcHeapWidget::viewChunkInfo);
    connect(binInfoAction, &QAction::triggered, this, &GlibcHeapWidget::viewBinInfo);
    connect(ui->binsButton, &QPushButton::clicked, this, &GlibcHeapWidget::viewBinInfo);
    connect(ui->arenaButton, &QPushButton::clicked, this, &GlibcHeapWidget::viewArenaInfo);

    addressableItemContextMenu.addAction(chunkInfoAction);
    addressableItemContextMenu.addAction(binInfoAction);
    addActions(addressableItemContextMenu.actions());

    refreshDeferrer = dynamic_cast<CutterDockWidget *>(parent)->createRefreshDeferrer(
            [this]() { updateContents(); });
}

GlibcHeapWidget::~GlibcHeapWidget() {}

GlibcHeapModel::GlibcHeapModel(Session *session, QObject *parent)
    : QAbstractTableModel(parent), session(session)
{
}

void GlibcHeapWidget::updateArenas()
{
    arenas = LOCK(session, { return rizin->getArenas(); });

    // store the currently selected arena's index
    int currentIndex = arenaSelectorView->currentIndex();
    arenaSelectorView->clear();

    // add the new arenas to the arena selector
    for (auto &arena : arenas) {
        arenaSelectorView->addItem(rzAddressString(arena.offset)
                                   + QString(" (" + arena.type + " Arena)"));
    }

    // check if arenas reduced or invalid index and restore the previously selected arena
    if (arenaSelectorView->count() <= currentIndex || currentIndex == -1) {
        currentIndex = 0;
    }
    arenaSelectorView->setCurrentIndex(currentIndex);
}

void GlibcHeapWidget::onArenaSelected(int index)
{
    if (index == -1) {
        modelHeap->arenaAddr = 0;
    } else {
        modelHeap->arenaAddr = arenas[index].offset;
    }

    updateChunks();
}

void GlibcHeapWidget::updateContents()
{
    if (!refreshDeferrer->attemptRefresh(nullptr) || session->debug()->isDebugTaskInProgress()) {
        return;
    }

    updateArenas();
    updateChunks();
}

void GlibcHeapWidget::updateChunks()
{
    modelHeap->reload();
    viewHeap->resizeColumnsToContents();
}

void GlibcHeapWidget::customMenuRequested(QPoint pos)
{
    addressableItemContextMenu.exec(viewHeap->viewport()->mapToGlobal(pos));
}

void GlibcHeapModel::reload()
{
    beginResetModel();
    values.clear();
    values = LOCK(session, { return rizin->getHeapChunks(arenaAddr); });
    endResetModel();
}

int GlibcHeapModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

int GlibcHeapModel::rowCount(const QModelIndex &) const
{
    return this->values.size();
}

QVariant GlibcHeapModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= values.count()) {
        return QVariant();
    }

    const auto &item = values.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case OffsetColumn:
            return rzAddressString(item.offset);
        case SizeColumn:
            return rzHexString(item.size);
        case StatusColumn:
            return item.status;
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

QVariant GlibcHeapModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    Q_UNUSED(orientation);
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case OffsetColumn:
            return tr("Offset");
        case SizeColumn:
            return tr("Size");
        case StatusColumn:
            return tr("Status");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

void GlibcHeapWidget::onDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid()) {
        return;
    }

    const int column = index.column();
    if (column == GlibcHeapModel::OffsetColumn) {
        const QString item = index.data().toString();
        LOCK(session, { rizin->seek(item); });
        main->showMemoryWidget(MemoryWidgetType::Hexdump);
    }
}

void GlibcHeapWidget::onCurrentChanged(const QModelIndex &current, const QModelIndex &prev)
{
    Q_UNUSED(current)
    Q_UNUSED(prev)

    auto currentIndex = viewHeap->selectionModel()->currentIndex();
    const QString offsetString =
            currentIndex.sibling(currentIndex.row(), GlibcHeapModel::OffsetColumn)
                    .data()
                    .toString();
    addressableItemContextMenu.setTarget(LOCK(session, { return rizin->math(offsetString); }));
}

void GlibcHeapWidget::viewChunkInfo()
{
    auto currentIndex = viewHeap->selectionModel()->currentIndex();
    const QString offsetString =
            currentIndex.sibling(currentIndex.row(), GlibcHeapModel::OffsetColumn)
                    .data()
                    .toString();
    const QString status = currentIndex.sibling(currentIndex.row(), GlibcHeapModel::StatusColumn)
                                   .data()
                                   .toString();

    GlibcHeapInfoDialog heapInfoDialog(
            session, LOCK(session, { return rizin->math(offsetString); }), status, this);
    heapInfoDialog.exec();
}

void GlibcHeapWidget::viewBinInfo()
{
    GlibcHeapBinsDialog heapBinsDialog(session, modelHeap->arenaAddr, main, this);
    heapBinsDialog.exec();
}

void GlibcHeapWidget::viewArenaInfo()
{
    // find the active arena
    Arena currentArena;
    for (auto &arena : arenas) {
        if (arena.offset == modelHeap->arenaAddr) {
            currentArena = arena;
            break;
        }
    }

    ArenaInfoDialog arenaInfoDialog(currentArena, this);
    arenaInfoDialog.exec();
}
