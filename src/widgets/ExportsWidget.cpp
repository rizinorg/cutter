#include "ExportsWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "shortcuts/ShortcutManager.h"
#include "ui_ListDockWidget.h"

#include <QShortcut>

ExportsModel::ExportsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int ExportsModel::rowCount(const QModelIndex &) const
{
    return exports.count();
}

int ExportsModel::columnCount(const QModelIndex &) const
{
    return ExportsModel::ColumnCount;
}

QVariant ExportsModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= exports.count()) {
        return QVariant();
    }

    const ExportDescription &exp = exports.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ExportsModel::OffsetColumn:
            return rzAddressString(exp.vaddr);
        case ExportsModel::SizeColumn:
            return rzSizeString(exp.size);
        case ExportsModel::TypeColumn:
            return exp.type;
        case ExportsModel::NameColumn:
            return exp.name;
        case ExportsModel::CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(exp.vaddr); });
        default:
            return QVariant();
        }
    case ExportsModel::ExportDescriptionRole:
        return QVariant::fromValue(exp);
    default:
        return QVariant();
    }
}

QVariant ExportsModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case ExportsModel::OffsetColumn:
            return tr("Address");
        case ExportsModel::SizeColumn:
            return tr("Size");
        case ExportsModel::TypeColumn:
            return tr("Type");
        case ExportsModel::NameColumn:
            return tr("Name");
        case ExportsModel::CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA ExportsModel::address(const QModelIndex &index) const
{
    const ExportDescription &exp = exports.at(index.row());
    return exp.vaddr;
}

QString ExportsModel::name(const QModelIndex &index) const
{
    const ExportDescription &exp = exports.at(index.row());
    return exp.name;
}

ExportsProxyModel::ExportsProxyModel(Session *session, ExportsModel *source_model, QObject *parent)
    : AddressableFilterProxyModel(source_model, parent), session(session)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

bool ExportsProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    auto exp = index.data(ExportsModel::ExportDescriptionRole).value<ExportDescription>();

    return qhelpers::filterStringContains(exp.name, this);
}

bool ExportsProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    auto leftExp = left.data(ExportsModel::ExportDescriptionRole).value<ExportDescription>();
    auto rightExp = right.data(ExportsModel::ExportDescriptionRole).value<ExportDescription>();

    switch (left.column()) {
    case ExportsModel::SizeColumn:
        if (leftExp.size != rightExp.size) {
            return leftExp.size < rightExp.size;
        }
    // fallthrough
    case ExportsModel::OffsetColumn:
        if (leftExp.vaddr != rightExp.vaddr) {
            return leftExp.vaddr < rightExp.vaddr;
        }
    // fallthrough
    case ExportsModel::NameColumn:
        if (leftExp.name != rightExp.name) {
            return leftExp.name < rightExp.name;
        }
    // fallthrough
    case ExportsModel::TypeColumn:
        if (leftExp.type != rightExp.type) {
            return leftExp.type < rightExp.type;
        }
    // fallthrough
    case ExportsModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftExp.vaddr) < rizin->getCommentAt(rightExp.vaddr);
        });
    default:
        break;
    }

    // fallback
    return leftExp.vaddr < rightExp.vaddr;
}

ExportsWidget::ExportsWidget(Session *session, MainWindow *main)
    : ListDockWidget(session, main),
      exportsModel(new ExportsModel(session, this)),
      exportsProxyModel(new ExportsProxyModel(session, exportsModel, this))
{
    setWindowTitle(tr("Exports"));
    setObjectName("ExportsWidget");

    setModels(exportsProxyModel);

    ui->treeView->sortByColumn(ExportsModel::OffsetColumn, Qt::AscendingOrder);
    connect(ui->treeView->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        AddressableItemContextMenu *contextMenu = ui->treeView->getItemContextMenu();
        const QModelIndex index = ui->treeView->selectionModel()->currentIndex();
        if (index.isValid()) {
            const QVariant variant =
                    exportsProxyModel->data(index, ExportsModel::ExportDescriptionRole);
            if (variant.canConvert<ExportDescription>()) {
                auto exp = variant.value<ExportDescription>();
                contextMenu->toggleBreakpointAction(exp.type == "FUNC");
                return;
            }
        }
        contextMenu->toggleBreakpointAction(false);
    });

    const QShortcut *toggleShortcut = Shortcuts()->makeQShortcut("Exports.toggle", main);
    connect(toggleShortcut, &QShortcut::activated, this, [=, this]() { toggleDockWidget(true); });

    session->connect(&DebugController::codeRebased, this, &ExportsWidget::refreshExports);
    session->connect(&Session::refreshAll, this, &ExportsWidget::refreshExports);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(exportsModel, ExportsModel::CommentColumn);
    });
}

ExportsWidget::~ExportsWidget() {}

void ExportsWidget::refreshExports()
{
    exportsModel->beginResetModel();
    exportsModel->exports = LOCK(session, { return rizin->getAllExports(); });
    exportsModel->endResetModel();

    qhelpers::adjustColumns(ui->treeView, 3, 0);
}
