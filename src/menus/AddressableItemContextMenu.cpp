#include "AddressableItemContextMenu.h"

#include "MainWindow.h"
#include "dialogs/CommentsDialog.h"
#include "dialogs/XrefsDialog.h"
#include "shortcuts/ShortcutManager.h"

#include <QApplication>
#include <QClipboard>
#include <QJsonArray>
#include <QPushButton>
#include <QShortcut>
#include <QtCore>

#include <utility>

AddressableItemContextMenu::AddressableItemContextMenu(QWidget *parent, MainWindow *mainWindow)
    : AddressableItemContextMenu(parent, mainWindow, mainWindow->getSession())
{
}

AddressableItemContextMenu::AddressableItemContextMenu(QWidget *parent, MainWindow *mainWindow, Session *session)
    : QMenu(parent), mainWindow(mainWindow), session(session)
{
    actionShowInMenu = new QAction(tr("Show in"), this);
    actionCopyAddress = Shortcuts()->makeAction("General.copyAddress", this);
    actionShowXrefs = Shortcuts()->makeAction("General.showXRefs", this);
    actionAddComment = Shortcuts()->makeAction("General.addComment", this);
    actionToggleBreakpoint = Shortcuts()->makeAction("Debug.toggleBreakpoint", this);

    connect(actionCopyAddress, &QAction::triggered, this,
            &AddressableItemContextMenu::onActionCopyAddress);
    actionCopyAddress->setShortcutContext(Qt::ShortcutContext::WidgetWithChildrenShortcut);

    connect(actionShowXrefs, &QAction::triggered, this,
            &AddressableItemContextMenu::onActionShowXrefs);
    actionShowXrefs->setShortcutContext(Qt::ShortcutContext::WidgetWithChildrenShortcut);

    connect(actionAddComment, &QAction::triggered, this,
            &AddressableItemContextMenu::onActionAddComment);
    actionAddComment->setShortcutContext(Qt::ShortcutContext::WidgetWithChildrenShortcut);

    connect(actionToggleBreakpoint, &QAction::triggered, this,
            &AddressableItemContextMenu::onActionToggleBreakpoint);
    actionToggleBreakpoint->setShortcutContext(Qt::ShortcutContext::WidgetWithChildrenShortcut);

    addAction(actionShowInMenu);
    addAction(actionCopyAddress);
    addAction(actionShowXrefs);
    addSeparator();
    addAction(actionAddComment);
    addAction(actionToggleBreakpoint);

    addSeparator();
    pluginMenu = mainWindow->getContextMenuExtensions(MainWindow::ContextMenuType::Addressable);
    pluginMenuAction = addMenu(pluginMenu);
    addSeparator();

    setHasTarget(hasTarget);

    connect(this, &QMenu::aboutToShow, this, &AddressableItemContextMenu::aboutToShowSlot);
}

AddressableItemContextMenu::~AddressableItemContextMenu() {}

void AddressableItemContextMenu::setWholeFunction(bool wholeFunciton)
{
    this->wholeFunction = wholeFunciton;
}

void AddressableItemContextMenu::setOffset(RVA offset)
{
    setTarget(offset);
}

void AddressableItemContextMenu::setTarget(RVA offset, QString name)
{
    this->offset = offset;
    this->name = std::move(name);
    setHasTarget(true);
}

void AddressableItemContextMenu::clearTarget()
{
    setHasTarget(false);
}

void AddressableItemContextMenu::toggleBreakpointAction(bool enabled)
{
    breakpointActionEnabled = enabled;
    // Update actionToggleBreakpoint visibility
    setHasTarget(hasTarget);
}

void AddressableItemContextMenu::onActionCopyAddress() const
{
    auto clipboard = QApplication::clipboard();
    clipboard->setText(rzAddressString(offset));
}

void AddressableItemContextMenu::onActionShowXrefs()
{
    emit xrefsTriggered();
    XrefsDialog dialog(session, mainWindow, true);
    const QString tmpName = name;
    if (name.isEmpty()) {
        name = rzAddressString(offset);
    }
    dialog.fillRefsForAddress(offset, name, wholeFunction);
    dialog.exec();
}

void AddressableItemContextMenu::onActionAddComment()
{
    CommentsDialog::addOrEditComment(session, offset, this);
}

void AddressableItemContextMenu::onActionToggleBreakpoint() const
{
    LOCK(session, { rizin->toggleBreakpoint(offset); });
}

void AddressableItemContextMenu::aboutToShowSlot()
{
    if (LOCK(session, { return rizin->getCommentAt(offset); }).isEmpty()) {
        actionAddComment->setText(tr("Add Comment"));
    } else {
        actionAddComment->setText(tr("Edit Comment"));
    }

    if (LOCK(session, { return rizin->breakpointIndexAt(offset); }) < 0) {
        actionToggleBreakpoint->setText(tr("Add Breakpoint"));
    } else {
        actionToggleBreakpoint->setText(tr("Remove Breakpoint"));
    }

    if (actionShowInMenu->menu()) {
        actionShowInMenu->menu()->deleteLater();
    }
    actionShowInMenu->setMenu(mainWindow->createShowInMenu(this, offset));

    pluginMenuAction->setVisible(!pluginMenu->isEmpty());
    for (QAction *pluginAction : pluginMenu->actions()) {
        pluginAction->setData(QVariant::fromValue(offset));
    }
}

void AddressableItemContextMenu::setHasTarget(bool hasTarget)
{
    this->hasTarget = hasTarget;
    actionShowInMenu->setEnabled(hasTarget);
    actionCopyAddress->setEnabled(hasTarget);
    actionShowXrefs->setEnabled(hasTarget);
    actionAddComment->setEnabled(hasTarget);
    actionToggleBreakpoint->setEnabled(hasTarget && breakpointActionEnabled);
    actionToggleBreakpoint->setVisible(hasTarget && breakpointActionEnabled);
}
