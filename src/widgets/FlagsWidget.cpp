#include "FlagsWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "shortcuts/ShortcutManager.h"
#include "ui_FlagsWidget.h"

#include <QComboBox>
#include <QInputDialog>
#include <QMenu>
#include <QShortcut>
#include <QStandardItemModel>
#include <QTreeWidget>

FlagsModel::FlagsModel(Session *session, QObject *parent)
    : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

int FlagsModel::rowCount(const QModelIndex &) const
{
    return flags.count();
}

int FlagsModel::columnCount(const QModelIndex &) const
{
    return Columns::COUNT;
}

QVariant FlagsModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= flags.count()) {
        return QVariant();
    }

    const FlagDescription &flag = flags.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case SIZE:
            return rzSizeString(flag.size);
        case OFFSET:
            return rzAddressString(flag.offset);
        case NAME:
            return flag.name;
        case REALNAME:
            return flag.realname;
        case COMMENT:
            return LOCK(session, { return rizin->getCommentAt(flag.offset); });
        default:
            return QVariant();
        }
    case flagDescriptionRole:
        return QVariant::fromValue(flag);
    default:
        return QVariant();
    }
}

QVariant FlagsModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case SIZE:
            return tr("Size");
        case OFFSET:
            return tr("Offset");
        case NAME:
            return tr("Name");
        case REALNAME:
            return tr("Real Name");
        case COMMENT:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

RVA FlagsModel::address(const QModelIndex &index) const
{
    const FlagDescription &flag = flags.at(index.row());
    return flag.offset;
}

QString FlagsModel::name(const QModelIndex &index) const
{
    const FlagDescription &flag = flags.at(index.row());
    return flag.name;
}

const FlagDescription *FlagsModel::description(QModelIndex index) const
{
    if (index.row() < flags.size()) {
        return &flags.at(index.row());
    }
    return nullptr;
}

FlagsSortFilterProxyModel::FlagsSortFilterProxyModel(Session *session, FlagsModel *source_model,
                                                     QObject *parent)
    : AddressableFilterProxyModel(source_model, parent), session(session)
{
}

bool FlagsSortFilterProxyModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QModelIndex index = sourceModel()->index(row, 0, parent);
    const auto flag = index.data(FlagsModel::flagDescriptionRole).value<FlagDescription>();
    return qhelpers::filterStringContains(flag.name, this);
}

bool FlagsSortFilterProxyModel::lessThan(const QModelIndex &left, const QModelIndex &right) const
{
    auto source = static_cast<FlagsModel *>(sourceModel());
    auto leftFlag = source->description(left);
    auto rightFlag = source->description(right);

    switch (left.column()) {
    case FlagsModel::SIZE:
        if (leftFlag->size != rightFlag->size) {
            return leftFlag->size < rightFlag->size;
        }
    // fallthrough
    case FlagsModel::OFFSET:
        if (leftFlag->offset != rightFlag->offset) {
            return leftFlag->offset < rightFlag->offset;
        }
    // fallthrough
    case FlagsModel::NAME:
        return leftFlag->name < rightFlag->name;

    case FlagsModel::REALNAME:
        return leftFlag->realname < rightFlag->realname;

    case FlagsModel::COMMENT:
        return LOCK(session, {
            return rizin->getCommentAt(leftFlag->offset) < rizin->getCommentAt(rightFlag->offset);
        });

    default:
        break;
    }

    // fallback
    return leftFlag->offset < rightFlag->offset;
}

FlagsWidget::FlagsWidget(Session *session, MainWindow *main)
    : CutterDockWidget(session, main),
      ui(new Ui::FlagsWidget),
      main(main),
      flagsModel(new FlagsModel(session, this)),
      flagsProxyModel(new FlagsSortFilterProxyModel(session, flagsModel, this))
{
    ui->setupUi(this);

    ui->quickFilterView->setLabelText(tr("Flagspace:"));
    connect(ui->quickFilterView, &ComboQuickFilterView::filterTextChanged, flagsProxyModel,
            &QSortFilterProxyModel::setFilterWildcard);
    ui->flagsTreeView->setMainWindow(session, mainWindow);
    ui->flagsTreeView->setModel(static_cast<AddressableItemModelI *>(flagsProxyModel));
    ui->flagsTreeView->sortByColumn(FlagsModel::OFFSET, Qt::AscendingOrder);

    ui->quickFilterView->attachTo(ui->flagsTreeView, this);
    connect(ui->quickFilterView, &ComboQuickFilterView::filterTextChanged, this,
            [this] { ui->quickFilterView->setItemCount(flagsProxyModel->rowCount()); });

    setScrollMode();

    session->connect(&RizinWrapper::flagsChanged, this, &FlagsWidget::flagsChanged);
    session->connect(&DebugController::codeRebased, this, &FlagsWidget::flagsChanged);
    session->connect(&Session::refreshAll, this, &FlagsWidget::refreshFlagspaces);
    session->connect(&RizinWrapper::commentsChanged, this,
                     [this]() { qhelpers::emitColumnChanged(flagsModel, FlagsModel::COMMENT); });

    auto menu = ui->flagsTreeView->getItemContextMenu();
    menu->addSeparator();
    menu->addAction(ui->actionRename);
    menu->addAction(ui->actionDelete);
    addAction(ui->actionRename);
    addAction(ui->actionDelete);

    connect(ui->quickFilterView->comboBox(), &QComboBox::currentTextChanged, this,
            &FlagsWidget::onFlagspaceComboCurrentTextChanged);
    connect(ui->actionRename, &QAction::triggered, this, &FlagsWidget::onActionRenameTriggered);
    connect(ui->actionDelete, &QAction::triggered, this, &FlagsWidget::onActionDeleteTriggered);
}

FlagsWidget::~FlagsWidget() {}

void FlagsWidget::onFlagspaceComboCurrentTextChanged(const QString &arg1)
{
    Q_UNUSED(arg1);

    refreshFlags();
}

void FlagsWidget::onActionRenameTriggered()
{
    const auto flag = ui->flagsTreeView->selectionModel()
                              ->currentIndex()
                              .data(FlagsModel::flagDescriptionRole)
                              .value<FlagDescription>();

    bool ok;
    const QString newName =
            QInputDialog::getText(this, tr("Rename flag %1").arg(flag.name), tr("Flag name:"),
                                  QLineEdit::Normal, flag.name, &ok);
    if (ok && !newName.isEmpty()) {
        LOCK(session, { rizin->renameFlag(flag.name, newName); });
    }
}

void FlagsWidget::onActionDeleteTriggered()
{
    const auto flag = ui->flagsTreeView->selectionModel()
                              ->currentIndex()
                              .data(FlagsModel::flagDescriptionRole)
                              .value<FlagDescription>();
    LOCK(session, { rizin->delFlag(flag.name); });
}

void FlagsWidget::flagsChanged()
{
    refreshFlagspaces();
}

void FlagsWidget::refreshFlagspaces()
{
    int curIdx = ui->quickFilterView->comboBox()->currentIndex();
    if (curIdx < 0) {
        curIdx = 0;
    }

    disableFlagRefresh =
            true; // prevent duplicate flag refresh caused by flagspaceCombo modifications
    ui->quickFilterView->comboBox()->clear();
    ui->quickFilterView->comboBox()->addItem(tr("(all)"));

    for (const FlagspaceDescription &i : LOCK(session, { return rizin->getAllFlagspaces(); })) {
        ui->quickFilterView->comboBox()->addItem(i.name, QVariant::fromValue(i));
    }

    if (curIdx > 0) {
        ui->quickFilterView->comboBox()->setCurrentIndex(curIdx);
    }
    disableFlagRefresh = false;

    refreshFlags();
}

void FlagsWidget::refreshFlags()
{
    if (disableFlagRefresh) {
        return;
    }
    QString flagspace;

    const QVariant flagspaceData = ui->quickFilterView->comboBox()->currentData();
    if (flagspaceData.isValid()) {
        flagspace = flagspaceData.value<FlagspaceDescription>().name;
    }

    flagsModel->beginResetModel();
    flagsModel->flags = LOCK(session, { return rizin->getAllFlags(flagspace); });
    flagsModel->endResetModel();

    // set the initial item count
    ui->quickFilterView->setItemCount(flagsProxyModel->rowCount());
}

void FlagsWidget::setScrollMode()
{
    qhelpers::setVerticalScrollMode(ui->flagsTreeView);
}
