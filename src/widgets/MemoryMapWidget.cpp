#include "MemoryMapWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "ui_ListDockWidget.h"

#include <QShortcut>

MemoryMapModel::MemoryMapModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int MemoryMapModel::rowCount(const QModelIndex &) const
{
    return memoryMaps.count();
}

int MemoryMapModel::columnCount(const QModelIndex &) const
{
    return MemoryMapModel::ColumnCount;
}

QVariant MemoryMapModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= memoryMaps.count()) {
        return QVariant();
    }

    const MemoryMapDescription &memoryMap = memoryMaps.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case AddrStartColumn:
            return rzAddressString(memoryMap.addrStart);
        case AddrEndColumn:
            return rzAddressString(memoryMap.addrEnd);
        case NameColumn:
            return memoryMap.name;
        case PermColumn:
            return memoryMap.permission;
        case CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(memoryMap.addrStart); });
        default:
            return QVariant();
        }
    case MemoryDescriptionRole:
        return QVariant::fromValue(memoryMap);
    default:
        return QVariant();
    }
}

QVariant MemoryMapModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case AddrStartColumn:
            return tr("Offset start");
        case AddrEndColumn:
            return tr("Offset end");
        case NameColumn:
            return tr("Name");
        case PermColumn:
            return tr("Permissions");
        case CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA MemoryMapModel::address(const QModelIndex &index) const
{
    const MemoryMapDescription &memoryMap = memoryMaps.at(index.row());
    return memoryMap.addrStart;
}

MemoryProxyModel::MemoryProxyModel(Session *session, MemoryMapModel *sourceModel, QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent), session(session)
{
}

bool MemoryProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    const auto item =
            index.data(MemoryMapModel::MemoryDescriptionRole).value<MemoryMapDescription>();
    return qhelpers::filterStringContains(item.name, this);
}

bool MemoryProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    const auto leftMemMap =
            left.data(MemoryMapModel::MemoryDescriptionRole).value<MemoryMapDescription>();
    const auto rightMemMap =
            right.data(MemoryMapModel::MemoryDescriptionRole).value<MemoryMapDescription>();

    switch (left.column()) {
    case MemoryMapModel::AddrStartColumn:
        return leftMemMap.addrStart < rightMemMap.addrStart;
    case MemoryMapModel::AddrEndColumn:
        return leftMemMap.addrEnd < rightMemMap.addrEnd;
    case MemoryMapModel::NameColumn:
        return leftMemMap.name < rightMemMap.name;
    case MemoryMapModel::PermColumn:
        return leftMemMap.permission < rightMemMap.permission;
    case MemoryMapModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftMemMap.addrStart)
                    < rizin->getCommentAt(rightMemMap.addrStart);
        });
    default:
        break;
    }

    return leftMemMap.addrStart < rightMemMap.addrStart;
}

MemoryMapWidget::MemoryMapWidget(Session *session, MainWindow *main)
    : ListDockWidget(session, main),
      memoryModel(new MemoryMapModel(session, this)),
      memoryProxyModel(new MemoryProxyModel(session, memoryModel, this)),
      refreshDeferrer(createRefreshDeferrer([this]() { refreshMemoryMap(); }))
{
    setWindowTitle(tr("Memory Map"));
    setObjectName("MemoryMapWidget");

    setModels(memoryProxyModel);
    ui->treeView->sortByColumn(MemoryMapModel::AddrStartColumn, Qt::AscendingOrder);

    session->connect(&Session::refreshAll, this, &MemoryMapWidget::refreshMemoryMap);
    session->connect(&RizinWrapper::registersChanged, this, &MemoryMapWidget::refreshMemoryMap);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(memoryModel, MemoryMapModel::CommentColumn);
    });
    connect(ui->quickFilterView, &QuickFilterView::filterTextChanged, this,
            [this] { ui->quickFilterView->setItemCount(memoryProxyModel->rowCount()); });
}

MemoryMapWidget::~MemoryMapWidget() = default;

void MemoryMapWidget::refreshMemoryMap()
{
    if (!refreshDeferrer->attemptRefresh(nullptr)) {
        return;
    }

    if (session->debug()->isCurrentlyEmulating()) {
        return;
    }
    memoryModel->beginResetModel();
    memoryModel->memoryMaps = LOCK(session, { return rizin->getMemoryMap(); });
    memoryModel->endResetModel();

    ui->treeView->resizeColumnToContents(0);
    ui->treeView->resizeColumnToContents(1);
    ui->treeView->resizeColumnToContents(2);

    // set the initial item count
    ui->quickFilterView->setItemCount(memoryProxyModel->rowCount());
}
