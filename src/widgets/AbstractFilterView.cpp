#include "AbstractFilterView.h"

#include "common/Configuration.h"
#include "common/Helpers.h"
#include "shortcuts/ShortcutManager.h"

#include <QAbstractItemView>
#include <QAction>
#include <QMenu>
#include <QShortcut>

AbstractFilterView::AbstractFilterView(QWidget *parent) : QWidget(parent) {}

void AbstractFilterView::setupSharedConnections()
{
    debounceTimer = new QTimer(this);
    debounceTimer->setSingleShot(true);

    connect(debounceTimer, &QTimer::timeout, this,
            [this]() { emit filterTextChanged(lineEdit()->text()); });

    connect(lineEdit(), &QLineEdit::textChanged, this, [this]() { debounceTimer->start(150); });
}

void AbstractFilterView::setItemCount(int count)
{
    lineEdit()->setItemCount(count);
}

void AbstractFilterView::showItemCount(bool show)
{
    lineEdit()->showItemCount(show);
}

void AbstractFilterView::showFilter()
{
    show();
    lineEdit()->setFocus();
}

void AbstractFilterView::clearFilter() const
{
    lineEdit()->setText("");
}

void AbstractFilterView::attachTo(QAbstractItemView *list, QWidget *scope)
{
    QList<QWidget *> scopes = { scope ? scope : list };
    if (!scopes.first()->isAncestorOf(this)) {
        scopes << this;
    }

    for (QWidget *widget : std::as_const(scopes)) {
        QShortcut *find = Shortcuts()->makeQShortcut("General.showFilter", widget);
        find->setContext(Qt::WidgetWithChildrenShortcut);
        connect(find, &QShortcut::activated, this, &AbstractFilterView::showFilter);

        QShortcut *esc = Shortcuts()->makeQShortcut("General.clearFilter", widget);
        esc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(esc, &QShortcut::activated, this, &AbstractFilterView::clearOrCloseFilter);
        escShortcuts << esc;
    }

    connect(this, &AbstractFilterView::filterClosed, list,
            [list]() { list->setFocus(Qt::ShortcutFocusReason); });
    connect(lineEdit(), &QLineEdit::textChanged, this, &AbstractFilterView::updateEscShortcuts);
    updateEscShortcuts();
}

void AbstractFilterView::clearOrCloseFilter()
{
    if (!lineEdit()->text().isEmpty()) {
        lineEdit()->setText("");
    } else if (isClosable()) {
        closeFilter();
    }
}

void AbstractFilterView::updateEscShortcuts()
{
    const bool hasWork = !lineEdit()->text().isEmpty() || (isClosable() && isVisible());
    for (QShortcut *esc : std::as_const(escShortcuts)) {
        esc->setEnabled(hasWork);
    }
}

void AbstractFilterView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateEscShortcuts();
}

void AbstractFilterView::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateEscShortcuts();
}

void AbstractFilterView::closeFilter()
{
    lineEdit()->setText("");
    hide();
    emit filterClosed();
}

void AbstractFilterView::showCustomContextMenu(const QPoint &pos)
{
    const QWidget *child = this->childAt(pos);

    QMenu *menu;
    QMenu *optionsMenu;

    if (child && (child == lineEdit() || child->parentWidget() == lineEdit())) {
        menu = lineEdit()->createStandardContextMenu();
        menu->addSeparator();
        optionsMenu = menu->addMenu(tr("Options"));
    } else {
        menu = new QMenu(this);
        optionsMenu = menu;
    }

    qhelpers::addGlobalSection(optionsMenu);
    auto *showItemCountAction = optionsMenu->addAction(tr("Show item count"));
    showItemCountAction->setCheckable(true);
    showItemCountAction->setChecked(Config()->getItemCountVisible());
    connect(showItemCountAction, &QAction::triggered, Config(),
            &Configuration::setItemCountVisible);

    auto *autoHideItemCountAction = optionsMenu->addAction(tr("Hide item count on overflow"));
    autoHideItemCountAction->setCheckable(true);
    autoHideItemCountAction->setChecked(Config()->getItemCountAutoHide());
    autoHideItemCountAction->setEnabled(showItemCountAction->isChecked());
    connect(autoHideItemCountAction, &QAction::triggered, Config(),
            &Configuration::setItemCountAutoHide);
    connect(Config(), &Configuration::itemCountOptionsChanged, menu,
            [showItemCountAction, autoHideItemCountAction]() {
                const bool visible = Config()->getItemCountVisible();
                showItemCountAction->setChecked(visible);
                autoHideItemCountAction->setChecked(Config()->getItemCountAutoHide());
                autoHideItemCountAction->setEnabled(visible);
            });

    menu->exec(this->mapToGlobal(pos));

    delete menu;
}
