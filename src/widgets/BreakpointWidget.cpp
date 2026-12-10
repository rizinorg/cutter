#include "BreakpointWidget.h"

#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "dialogs/BreakpointsDialog.h"
#include "shortcuts/ShortcutManager.h"
#include "ui_BreakpointWidget.h"
#include "widgets/BoolToggleDelegate.h"

#include <QCheckBox>
#include <QMenu>
#include <QStyledItemDelegate>

BreakpointModel::BreakpointModel(Session *session, QObject *parent) : AddressableItemModel<QAbstractListModel>(parent), session(session)
{
}

void BreakpointModel::refresh()
{
    beginResetModel();
    breakpoints = LOCK(session, { return rizin->getBreakpoints(); });
    endResetModel();
}

int BreakpointModel::rowCount(const QModelIndex &) const
{
    return breakpoints.count();
}

int BreakpointModel::columnCount(const QModelIndex &) const
{
    return BreakpointModel::ColumnCount;
}

static QString formatHwBreakpoint(int permission)
{
    char data[] = "rwx";
    if ((permission & (RZ_PERM_R | RZ_PERM_RW)) == 0) {
        data[0] = '-';
    }
    if ((permission & (RZ_PERM_W | RZ_PERM_RW)) == 0) {
        data[1] = '-';
    }
    if ((permission & RZ_PERM_X) == 0) {
        data[2] = '-';
    }
    return data;
}

QVariant BreakpointModel::data(const QModelIndex &index, int role) const
{
    if (index.row() >= breakpoints.count()) {
        return QVariant();
    }

    const BreakpointDescription &breakpoint = breakpoints.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case AddrColumn:
            return rzAddressString(breakpoint.addr);
        case NameColumn:
            return breakpoint.name;
        case TypeColumn:

            if (breakpoint.hw) {
                return tr("HW %1").arg(formatHwBreakpoint(breakpoint.permission));
            } else {
                return tr("SW");
            }
        case TraceColumn:
            return breakpoint.trace;
        case EnabledColumn:
            return breakpoint.enabled;
        case CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(breakpoint.addr); });
        default:
            return QVariant();
        }
    case Qt::EditRole:
        switch (index.column()) {
        case AddrColumn:
            return static_cast<quint64>(breakpoint.addr);
        case TraceColumn:
            return breakpoint.trace;
        case EnabledColumn:
            return breakpoint.enabled;
        default:
            return data(index, Qt::DisplayRole);
        }
    case BreakpointDescriptionRole:
        return QVariant::fromValue(breakpoint);
    default:
        return QVariant();
    }
}

QVariant BreakpointModel::headerData(int section, Qt::Orientation, int role) const
{
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case AddrColumn:
            return tr("Offset");
        case NameColumn:
            return tr("Name");
        case TypeColumn:
            return tr("Type");
        case TraceColumn:
            return tr("Tracing");
        case EnabledColumn:
            return tr("Enabled");
        case CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

bool BreakpointModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (index.row() >= breakpoints.count()) {
        return false;
    }

    BreakpointDescription &breakpoint = breakpoints[index.row()];

    switch (role) {
    case Qt::EditRole:
        switch (index.column()) {
        case TraceColumn:
            breakpoint.trace = value.toBool();
            LOCK(session, { rizin->setBreakpointTrace(breakpoint.index, breakpoint.trace); });
            emit dataChanged(index, index, { role, Qt::DisplayRole });
            return true;
        case EnabledColumn:
            breakpoint.enabled = value.toBool();
            if (breakpoint.enabled) {
                LOCK(session, { rizin->enableBreakpoint(breakpoint.addr); });
            } else {
                LOCK(session, { rizin->disableBreakpoint(breakpoint.addr); });
            }
            emit dataChanged(index, index, { role, Qt::DisplayRole });
            return true;
        default:
            return false;
        }

    default:
        return false;
    }
}

Qt::ItemFlags BreakpointModel::flags(const QModelIndex &index) const
{
    switch (index.column()) {
    case TraceColumn:
        return AddressableItemModel::flags(index) | Qt::ItemFlag::ItemIsEditable;
    case EnabledColumn:
        return AddressableItemModel::flags(index) | Qt::ItemFlag::ItemIsEditable;
    default:
        return AddressableItemModel::flags(index);
    }
}

RVA BreakpointModel::address(const QModelIndex &index) const
{
    if (index.row() < breakpoints.count()) {
        return breakpoints.at(index.row()).addr;
    }
    return RVA_INVALID;
}

BreakpointProxyModel::BreakpointProxyModel(BreakpointModel *sourceModel, QObject *parent)
    : AddressableFilterProxyModel(sourceModel, parent)
{
    // Use numeric values instead of numbers converted to strings if available
    this->setSortRole(Qt::EditRole);
}

BreakpointWidget::BreakpointWidget(Session *session, MainWindow *main)
    : CutterDockWidget(session, main),
      ui(new Ui::BreakpointWidget),
      breakpointModel(new BreakpointModel(session, this)),
      breakpointProxyModel(new BreakpointProxyModel(breakpointModel, this)),
      refreshDeferrer(createRefreshDeferrer([this]() { refreshBreakpoint(); }))
{
    ui->setupUi(this);

    ui->breakpointTreeView->setMainWindow(session, mainWindow);

    ui->breakpointTreeView->setModel(static_cast<AddressableItemModelI *>(breakpointProxyModel));
    ui->breakpointTreeView->sortByColumn(BreakpointModel::AddrColumn, Qt::AscendingOrder);
    ui->breakpointTreeView->setItemDelegate(new BoolToggleDelegate(this));

    setScrollMode();

    actionDelBreakpoint = Shortcuts()->makeAction("Breakpoint.delBreakpoint", this);
    actionDelBreakpoint->setShortcutContext(Qt::WidgetShortcut);
    connect(actionDelBreakpoint, &QAction::triggered, this, &BreakpointWidget::delBreakpoint);
    ui->breakpointTreeView->addAction(actionDelBreakpoint);

    actionToggleBreakpoint = Shortcuts()->makeAction("Breakpoint.toggleBreakpoint", this);
    actionToggleBreakpoint->setShortcutContext(Qt::WidgetShortcut);
    connect(actionToggleBreakpoint, &QAction::triggered, this, &BreakpointWidget::toggleBreakpoint);
    ui->breakpointTreeView->addAction(actionToggleBreakpoint);

    actionEditBreakpoint = new QAction(tr("Edit"), this);
    connect(actionEditBreakpoint, &QAction::triggered, this, &BreakpointWidget::editBreakpoint);

    auto contextMenu = ui->breakpointTreeView->getItemContextMenu();
    contextMenu->addAction(actionEditBreakpoint);
    contextMenu->addAction(actionToggleBreakpoint);
    contextMenu->addAction(actionDelBreakpoint);

    session->connect(&Session::refreshAll, this, &BreakpointWidget::refreshBreakpoint);
    session->connect(&RizinWrapper::breakpointsChanged, this,
                       &BreakpointWidget::refreshBreakpoint);
    session->connect(&DebugController::codeRebased, this, &BreakpointWidget::refreshBreakpoint);
    session->connect(&Session::refreshCodeViews, this, &BreakpointWidget::refreshBreakpoint);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(breakpointModel, BreakpointModel::CommentColumn);
    });
    connect(ui->addBreakpoint, &QAbstractButton::clicked, this,
            &BreakpointWidget::addBreakpointDialog);
    connect(ui->delBreakpoint, &QAbstractButton::clicked, this, &BreakpointWidget::delBreakpoint);
    connect(ui->delAllBreakpoints, &QAbstractButton::clicked, this,
            [this] { LOCK(session, { rizin->delAllBreakpoints(); }); });
}

BreakpointWidget::~BreakpointWidget() = default;

void BreakpointWidget::refreshBreakpoint()
{
    if (editing || !refreshDeferrer->attemptRefresh(nullptr)) {
        return;
    }

    breakpointModel->refresh();

    ui->breakpointTreeView->resizeColumnToContents(0);
    ui->breakpointTreeView->resizeColumnToContents(1);
    ui->breakpointTreeView->resizeColumnToContents(2);
}

void BreakpointWidget::setScrollMode()
{
    qhelpers::setVerticalScrollMode(ui->breakpointTreeView);
}

void BreakpointWidget::addBreakpointDialog()
{
    BreakpointsDialog::createNewBreakpoint(session, RVA_INVALID, this);
}

QVector<RVA> BreakpointWidget::getSelectedAddresses() const
{
    auto selection = ui->breakpointTreeView->selectionModel()->selectedRows();
    QVector<RVA> breakpointAddressese(selection.count());
    int index = 0;
    for (auto row : selection) {
        breakpointAddressese[index++] = breakpointProxyModel->address(row);
    }
    return breakpointAddressese;
}

void BreakpointWidget::delBreakpoint()
{
    auto breakpointsToRemove = getSelectedAddresses();
    for (auto address : breakpointsToRemove) {
        LOCK(session, { rizin->delBreakpoint(address); });
    }
}

void BreakpointWidget::toggleBreakpoint()
{
    auto selection = ui->breakpointTreeView->selectionModel()->selectedRows();
    editing = true;
    for (auto row : selection) {
        auto cell = breakpointProxyModel->index(row.row(), BreakpointModel::EnabledColumn);
        breakpointProxyModel->setData(cell, !cell.data(Qt::EditRole).toBool());
    }
    editing = false;
}

void BreakpointWidget::editBreakpoint()
{
    auto index = ui->breakpointTreeView->currentIndex();
    if (index.isValid()) {
        auto data = breakpointProxyModel->data(index, BreakpointModel::BreakpointDescriptionRole);
        if (!data.isNull()) {
            auto breakpoint = data.value<BreakpointDescription>();
            BreakpointsDialog::editBreakpoint(session, breakpoint, this);
        }
    }
}
