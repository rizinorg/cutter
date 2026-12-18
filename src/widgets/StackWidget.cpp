#include "StackWidget.h"

#include "QHeaderView"
#include "QMenu"
#include "common/Helpers.h"
#include "core/MainWindow.h"
#include "dialogs/EditInstructionDialog.h"
#include "ui_StackWidget.h"

StackWidget::StackWidget(Session *session, MainWindow *main)
    : CutterDockWidget(session, main),
      ui(new Ui::StackWidget),
      menuText(this),
      refreshDeferrer(createRefreshDeferrer([this]() { updateContents(); })),
      addressableItemContextMenu(session, this, main)
{
    ui->setupUi(this);

    // Setup stack model
    viewStack->setFont(Config()->getFont());
    viewStack->setModel(modelStack);
    viewStack->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    viewStack->verticalHeader()->hide();
    viewStack->setShowGrid(false);
    viewStack->setSortingEnabled(true);
    viewStack->setAutoScroll(false);
    viewStack->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    ui->verticalLayout->addWidget(viewStack);
    viewStack->setEditTriggers(
            viewStack->editTriggers()
            & ~(QAbstractItemView::DoubleClicked | QAbstractItemView::AnyKeyPressed));

    editAction = new QAction(tr("Edit stack value..."), this);
    viewStack->setContextMenuPolicy(Qt::CustomContextMenu);

    session->connect(&Session::refreshAll, this, &StackWidget::updateContents);
    session->connect(&RizinWrapper::registersChanged, this, &StackWidget::updateContents);
    session->connect(&RizinWrapper::stackChanged, this, &StackWidget::updateContents);
    session->connect(&RizinWrapper::commentsChanged, this, [this]() {
        qhelpers::emitColumnChanged(modelStack, StackModel::CommentColumn);
    });
    connect(Config(), &Configuration::fontsUpdated, this, &StackWidget::fontsUpdatedSlot);
    connect(viewStack, &QAbstractItemView::doubleClicked, this, &StackWidget::onDoubleClicked);
    connect(viewStack, &QWidget::customContextMenuRequested, this,
            &StackWidget::customMenuRequested);
    connect(editAction, &QAction::triggered, this, &StackWidget::editStack);
    connect(viewStack->selectionModel(), &QItemSelectionModel::currentChanged, this,
            &StackWidget::onCurrentChanged);

    addressableItemContextMenu.addAction(editAction);
    addActions(addressableItemContextMenu.actions());

    menuText.setSeparator(true);
    qhelpers::prependQAction(&menuText, &addressableItemContextMenu);
}

StackWidget::~StackWidget() = default;

void StackWidget::updateContents()
{
    if (!refreshDeferrer->attemptRefresh(nullptr) || session->debug()->isDebugTaskInProgress()) {
        return;
    }

    setStackGrid();
}

void StackWidget::setStackGrid()
{
    modelStack->reload();
    viewStack->resizeColumnsToContents();
}

void StackWidget::fontsUpdatedSlot()
{
    viewStack->setFont(Config()->getFont());
}

void StackWidget::onDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid()) {
        return;
    }
    // Check if we are clicking on the offset or value columns and seek if it is the case
    const int column = index.column();
    if (column <= StackModel::ValueColumn) {
        const QString item = index.data().toString();
        LOCK(session, { rizin->seek(item); });
        if (column == StackModel::OffsetColumn) {
            mainWindow->showMemoryWidget(MemoryWidgetType::Hexdump);
        } else {
            session->showMemoryWidget();
        }
    }
}

void StackWidget::customMenuRequested(QPoint pos)
{
    addressableItemContextMenu.exec(viewStack->viewport()->mapToGlobal(pos));
}

void StackWidget::editStack()
{
    bool ok;
    const int row = viewStack->selectionModel()->currentIndex().row();
    auto model = viewStack->model();
    const QString offset = model->index(row, StackModel::OffsetColumn).data().toString();
    EditInstructionDialog e(session, EDIT_NONE, this);
    e.setWindowTitle(tr("Edit stack at %1").arg(offset));

    const QString oldBytes = model->index(row, StackModel::ValueColumn).data().toString();
    e.setInstruction(oldBytes);

    if (e.exec()) {
        const QString bytes = e.getInstruction();
        if (bytes != oldBytes) {
            LOCK(session, { rizin->editBytesEndian(offset.toULongLong(&ok, 16), bytes); });
        }
    }
}

void StackWidget::onCurrentChanged(const QModelIndex &current, const QModelIndex &previous)
{
    Q_UNUSED(current)
    Q_UNUSED(previous)
    auto currentIndex = viewStack->selectionModel()->currentIndex();
    QString offsetString;
    if (currentIndex.column() != StackModel::DescriptionColumn) {
        offsetString = currentIndex.data().toString();
    } else {
        offsetString =
                currentIndex.sibling(currentIndex.row(), StackModel::ValueColumn).data().toString();
    }

    const RVA offset = LOCK(session, { return rizin->math(offsetString); });
    addressableItemContextMenu.setTarget(offset);
    if (currentIndex.column() == StackModel::OffsetColumn) {
        menuText.setText(tr("Stack position"));
    } else {
        menuText.setText(tr("Pointed memory"));
    }
}

StackModel::StackModel(Session *session, QObject *parent)
    : QAbstractTableModel(parent), session(session)
{
}

void StackModel::reload()
{
    const QList<AddrRefs> stackItems = LOCK(session, { return rizin->getStack(); });

    beginResetModel();
    values.clear();
    for (const AddrRefs &stackItem : stackItems) {
        Item item;

        item.offset = stackItem.addr;
        item.value = rzAddressString(stackItem.value);
        if (stackItem.ref) {
            item.refDesc = LOCK(session, { return rizin->formatRefDesc(stackItem.ref); });
        }

        values.push_back(item);
    }
    endResetModel();
}

int StackModel::rowCount(const QModelIndex &) const
{
    return this->values.size();
}

int StackModel::columnCount(const QModelIndex &) const
{
    return ColumnCount;
}

QVariant StackModel::data(const QModelIndex &index, int role) const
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
        case ValueColumn:
            return item.value;
        case DescriptionColumn:
            return item.refDesc.ref;
        case CommentColumn:
            return LOCK(session, { return rizin->getCommentAt(item.offset); });
        default:
            return QVariant();
        }
    case Qt::ForegroundRole:
        switch (index.column()) {
        case DescriptionColumn:
            return item.refDesc.refColor;
        default:
            return QVariant();
        }
    case StackDescriptionRole:
        return QVariant::fromValue(item);
    default:
        return QVariant();
    }
}

QVariant StackModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    Q_UNUSED(orientation);
    switch (role) {
    case Qt::DisplayRole:
        switch (section) {
        case OffsetColumn:
            return tr("Offset");
        case ValueColumn:
            return tr("Value");
        case DescriptionColumn:
            return tr("Reference");
        case CommentColumn:
            return tr("Comment");
        default:
            return QVariant();
        }
    default:
        return QVariant();
    }
}

bool StackModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || index.column() != ValueColumn) {
        return false;
    }

    auto currentData = data(index, StackDescriptionRole);
    if (!currentData.canConvert<StackModel::Item>()) {
        return false;
    }
    auto currentItem = currentData.value<StackModel::Item>();

    LOCK(session, { rizin->editBytesEndian(currentItem.offset, value.toString()); });
    return true;
}

Qt::ItemFlags StackModel::flags(const QModelIndex &index) const
{
    switch (index.column()) {
    case ValueColumn:
        return QAbstractTableModel::flags(index) | Qt::ItemIsEditable;
    default:
        return QAbstractTableModel::flags(index);
    }
}
