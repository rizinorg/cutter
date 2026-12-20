#include "SymbolsWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "ui_ListDockWidget.h"

#include <QShortcut>

SymbolsModel::SymbolsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int SymbolsModel::rowCount(const QModelIndex &) const
{
    return symbols.count();
}

int SymbolsModel::columnCount(const QModelIndex &) const
{
    return SymbolsModel::ColumnCount;
}

QVariant SymbolsModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= symbols.count()) {
        return QVariant();
    }

    const SymbolDescription &symbol = symbols.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case SymbolsModel::AddressColumn:
            return rzAddressString(symbol.vaddr);
        case SymbolsModel::TypeColumn:
            return QString("%1 %2").arg(symbol.bind, symbol.type).trimmed();
        case SymbolsModel::NameColumn:
            return symbol.name;
        case SymbolsModel::CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(symbol.vaddr); });
        default:
            return QVariant();
        }
    case SymbolsModel::SymbolDescriptionRole:
        return QVariant::fromValue(symbol);
    default:
        return QVariant();
    }
}

QVariant SymbolsModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case SymbolsModel::AddressColumn:
            return tr("Address");
        case SymbolsModel::TypeColumn:
            return tr("Type");
        case SymbolsModel::NameColumn:
            return tr("Name");
        case SymbolsModel::CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA SymbolsModel::address(const QModelIndex &index) const
{
    const SymbolDescription &symbol = symbols.at(index.row());
    return symbol.vaddr;
}

QString SymbolsModel::name(const QModelIndex &index) const
{
    const SymbolDescription &symbol = symbols.at(index.row());
    return symbol.name;
}

SymbolsProxyModel::SymbolsProxyModel(Session *session, SymbolsModel *sourceModel, QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent), session(session)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

bool SymbolsProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    auto symbol = index.data(SymbolsModel::SymbolDescriptionRole).value<SymbolDescription>();

    return qhelpers::filterStringContains(symbol.name, this);
}

bool SymbolsProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    auto leftSymbol = left.data(SymbolsModel::SymbolDescriptionRole).value<SymbolDescription>();
    auto rightSymbol = right.data(SymbolsModel::SymbolDescriptionRole).value<SymbolDescription>();

    switch (left.column()) {
    case SymbolsModel::AddressColumn:
        return leftSymbol.vaddr < rightSymbol.vaddr;
    case SymbolsModel::TypeColumn:
        return leftSymbol.type < rightSymbol.type;
    case SymbolsModel::NameColumn:
        return leftSymbol.name < rightSymbol.name;
    case SymbolsModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftSymbol.vaddr) < rizin->getCommentAt(rightSymbol.vaddr);
        });
    default:
        break;
    }

    return false;
}

SymbolsWidget::SymbolsWidget(Session *session, MainWindow *main)
    : ListDockWidget(session, main),
      symbolsModel(new SymbolsModel(session, this)),
      symbolsProxyModel(new SymbolsProxyModel(session, symbolsModel, this))
{
    setWindowTitle(tr("Symbols"));
    setObjectName("SymbolsWidget");

    setModels(symbolsProxyModel);
    ui->treeView->sortByColumn(SymbolsModel::AddressColumn, Qt::AscendingOrder);

    session->connect(&DebugController::codeRebased, this, &SymbolsWidget::refreshSymbols);
    session->connect(&Session::refreshAll, this, &SymbolsWidget::refreshSymbols);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(symbolsModel, SymbolsModel::CommentColumn);
    });
}

SymbolsWidget::~SymbolsWidget() {}

void SymbolsWidget::refreshSymbols()
{
    symbolsModel->beginResetModel();
    symbolsModel->symbols = LOCK(session, { return rizin->getAllSymbols(); });
    symbolsModel->endResetModel();

    qhelpers::adjustColumns(ui->treeView, SymbolsModel::ColumnCount, 0);
}
