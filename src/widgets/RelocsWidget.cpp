#include "RelocsWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "ui_ListDockWidget.h"

#include <QShortcut>
#include <QTreeWidget>

RelocsModel::RelocsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractTableModel>(parent), session(session)
{
}

int RelocsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : relocs.count();
}

int RelocsModel::columnCount(const QModelIndex &) const
{
    return RelocsModel::ColumnCount;
}

QVariant RelocsModel::data(const QModelIndex &index, int role) const
{
    const RelocDescription &reloc = relocs.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case RelocsModel::VAddrColumn:
            return rzAddressString(reloc.vaddr);
        case RelocsModel::TypeColumn:
            return reloc.type;
        case RelocsModel::NameColumn:
            return reloc.name;
        case RelocsModel::CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(reloc.vaddr); });
        default:
            break;
        }
        break;
    case RelocsModel::RelocDescriptionRole:
        return QVariant::fromValue(reloc);
    case RelocsModel::AddressRole:
        return static_cast<quint64>(reloc.vaddr);
    default:
        break;
    }
    return QVariant();
}

QVariant RelocsModel::headerData(int section, Qt::Orientation, int role) const
{
    if (role == Qt::DisplayRole) {
        switch (section) {
        case RelocsModel::VAddrColumn:
            return tr("Address");
        case RelocsModel::TypeColumn:
            return tr("Type");
        case RelocsModel::NameColumn:
            return tr("Name");
        case RelocsModel::CommentColumn:
            return tr("Comment");
        }
    }
    return QVariant();
}

RVA RelocsModel::address(const QModelIndex &index) const
{
    const RelocDescription &reloc = relocs.at(index.row());
    return reloc.vaddr;
}

QString RelocsModel::name(const QModelIndex &index) const
{
    const RelocDescription &reloc = relocs.at(index.row());
    return reloc.name;
}

void RelocsModel::reload()
{
    beginResetModel();
    relocs = LOCK(session, { return rizin->getAllRelocs(); });
    endResetModel();
}

RelocsProxyModel::RelocsProxyModel(Session *session, RelocsModel *sourceModel, QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent), session(session)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

bool RelocsProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    auto reloc = index.data(RelocsModel::RelocDescriptionRole).value<RelocDescription>();

    return qhelpers::filterStringContains(reloc.name, this);
}

bool RelocsProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    if (!left.isValid() || !right.isValid()) {
        return false;
    }

    if (left.parent().isValid() || right.parent().isValid()) {
        return false;
    }

    auto leftReloc = left.data(RelocsModel::RelocDescriptionRole).value<RelocDescription>();
    auto rightReloc = right.data(RelocsModel::RelocDescriptionRole).value<RelocDescription>();

    switch (left.column()) {
    case RelocsModel::VAddrColumn:
        return leftReloc.vaddr < rightReloc.vaddr;
    case RelocsModel::TypeColumn:
        return leftReloc.type < rightReloc.type;
    case RelocsModel::NameColumn:
        return leftReloc.name < rightReloc.name;
    case RelocsModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftReloc.vaddr) < rizin->getCommentAt(rightReloc.vaddr);
        });
    default:
        break;
    }

    return false;
}

RelocsWidget::RelocsWidget(Session *session, MainWindow *main)
    : ListDockWidget(session, main),
      relocsModel(new RelocsModel(session, this)),
      relocsProxyModel(new RelocsProxyModel(session, relocsModel, this))
{
    setWindowTitle(tr("Relocs"));
    setObjectName("RelocsWidget");

    setModels(relocsProxyModel);
    ui->treeView->sortByColumn(RelocsModel::NameColumn, Qt::AscendingOrder);

    session->connect(&DebugController::codeRebased, this, &RelocsWidget::refreshRelocs);
    session->connect(&Session::refreshAll, this, &RelocsWidget::refreshRelocs);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(relocsModel, RelocsModel::CommentColumn);
    });
}

RelocsWidget::~RelocsWidget() {}

void RelocsWidget::refreshRelocs()
{
    relocsModel->reload();
    qhelpers::adjustColumns(ui->treeView, 3, 0);
}
