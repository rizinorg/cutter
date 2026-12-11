#include "GlobalsWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "dialogs/GlobalVariableDialog.h"
#include "shortcuts/ShortcutManager.h"
#include "ui_GlobalsWidget.h"

#include <QMenu>
#include <QShortcut>

GlobalsModel::GlobalsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int GlobalsModel::rowCount(const QModelIndex &) const
{
    return globals.count();
}

int GlobalsModel::columnCount(const QModelIndex &) const
{
    return GlobalsModel::ColumnCount;
}

QVariant GlobalsModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= globals.count()) {
        return QVariant();
    }

    const GlobalDescription &global = globals.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case GlobalsModel::AddressColumn:
            return rzAddressString(global.addr);
        case GlobalsModel::TypeColumn:
            return QString(global.type).trimmed();
        case GlobalsModel::NameColumn:
            return global.name;
        case GlobalsModel::CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(global.addr); });
        default:
            return QVariant();
        }
    case GlobalsModel::GlobalDescriptionRole:
        return QVariant::fromValue(global);
    default:
        return QVariant();
    }
}

QVariant GlobalsModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case GlobalsModel::AddressColumn:
            return tr("Address");
        case GlobalsModel::TypeColumn:
            return tr("Type");
        case GlobalsModel::NameColumn:
            return tr("Name");
        case GlobalsModel::CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA GlobalsModel::address(const QModelIndex &index) const
{
    const GlobalDescription &global = globals.at(index.row());
    return global.addr;
}

QString GlobalsModel::name(const QModelIndex &index) const
{
    const GlobalDescription &global = globals.at(index.row());
    return global.name;
}

GlobalsProxyModel::GlobalsProxyModel(Session *session, GlobalsModel *sourceModel, QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent), session(session)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

bool GlobalsProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    auto global = index.data(GlobalsModel::GlobalDescriptionRole).value<GlobalDescription>();

    return qhelpers::filterStringContains(global.name, this);
}

bool GlobalsProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    auto leftGlobal = left.data(GlobalsModel::GlobalDescriptionRole).value<GlobalDescription>();
    auto rightGlobal = right.data(GlobalsModel::GlobalDescriptionRole).value<GlobalDescription>();

    switch (left.column()) {
    case GlobalsModel::AddressColumn:
        return leftGlobal.addr < rightGlobal.addr;
    case GlobalsModel::TypeColumn:
        return leftGlobal.type < rightGlobal.type;
    case GlobalsModel::NameColumn:
        return leftGlobal.name < rightGlobal.name;
    case GlobalsModel::CommentColumn:
        return LOCK(session, {
            return rizin->getCommentAt(leftGlobal.addr) < rizin->getCommentAt(rightGlobal.addr);
        });
    default:
        break;
    }

    return false;
}

void GlobalsWidget::editGlobal()
{
    const QModelIndex index = ui->treeView->currentIndex();

    if (!index.isValid()) {
        return;
    }

    const RVA globalVariableAddress = globalsProxyModel->address(index);

    GlobalVariableDialog dialog(session, globalVariableAddress, parentWidget());
    dialog.exec();
}

void GlobalsWidget::deleteGlobal()
{
    const QModelIndex index = ui->treeView->currentIndex();

    if (!index.isValid()) {
        return;
    }

    const RVA globalVariableAddress = globalsProxyModel->address(index);
    LOCK(session, { rizin->delGlobalVariable(globalVariableAddress); });
}

GlobalsWidget::GlobalsWidget(Session *session, MainWindow *main)
    : CutterDockWidget(session, main),
      ui(new Ui::GlobalsWidget),
      globalsModel(new GlobalsModel(session, this)),
      globalsProxyModel(new GlobalsProxyModel(session, globalsModel, this))
{
    ui->setupUi(this);
    ui->quickFilterView->setLabelText(tr("Category"));

    setWindowTitle(tr("Globals"));
    setObjectName("GlobalsWidget");

    // Set single select mode
    ui->treeView->setSelectionMode(QAbstractItemView::SingleSelection);

    ui->treeView->setMainWindow(session, mainWindow);

    // Setup up the model and the proxy model

    ui->treeView->setModel(static_cast<AddressableItemModelI *>(globalsProxyModel));
    ui->treeView->sortByColumn(GlobalsModel::AddressColumn, Qt::AscendingOrder);

    // Setup custom context menu
    ui->treeView->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(ui->quickFilterView, &ComboQuickFilterView::filterTextChanged, globalsProxyModel,
            &QSortFilterProxyModel::setFilterWildcard);

    connect(ui->quickFilterView, &ComboQuickFilterView::filterTextChanged, this,
            [this] { ui->quickFilterView->setItemCount(globalsProxyModel->rowCount()); });

    ui->quickFilterView->attachTo(ui->treeView, this);

    actionEditGlobal = new QAction(tr("Edit Global Variable"), this);
    actionDeleteGlobal = new QAction(tr("Delete Global Variable"), this);

    auto menu = ui->treeView->getItemContextMenu();
    menu->addAction(actionEditGlobal);
    menu->addAction(actionDeleteGlobal);

    connect(actionEditGlobal, &QAction::triggered, this, [this]() { editGlobal(); });
    connect(actionDeleteGlobal, &QAction::triggered, this, [this]() { deleteGlobal(); });

    session->connect(&RizinWrapper::globalVarsChanged, this, &GlobalsWidget::refreshGlobals);
    session->connect(&DebugController::codeRebased, this, &GlobalsWidget::refreshGlobals);
    session->connect(&Session::refreshAll, this, &GlobalsWidget::refreshGlobals);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(globalsModel, GlobalsModel::CommentColumn);
    });
}

GlobalsWidget::~GlobalsWidget() {}

void GlobalsWidget::refreshGlobals()
{
    globalsModel->beginResetModel();
    globalsModel->globals = LOCK(session, { return rizin->getAllGlobals(); });
    globalsModel->endResetModel();

    // set the initial item count
    ui->quickFilterView->setItemCount(globalsProxyModel->rowCount());

    qhelpers::adjustColumns(ui->treeView, GlobalsModel::ColumnCount, 0);
}
