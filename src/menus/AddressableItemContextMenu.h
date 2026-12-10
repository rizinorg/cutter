#ifndef ADDRESSABLEITEMCONTEXTMENU_H
#define ADDRESSABLEITEMCONTEXTMENU_H

#include "CutterCommon.h"

#include <QKeySequence>
#include <QMenu>

class MainWindow;
class Session;

/**
 * @brief Generic context menu for Addressable widgets
 */
class CUTTER_EXPORT AddressableItemContextMenu : public QMenu
{
    Q_OBJECT

public:
    CUTTER_DEPRECATED("Use AddressableItemContextMenu(Session *, QWidget *, MainWindow *) instead.")
    AddressableItemContextMenu(QWidget *parent, MainWindow *mainWindow);
    AddressableItemContextMenu(Session *session, QWidget *parent, MainWindow *mainWindow);
    ~AddressableItemContextMenu();

    /**
     * @brief Configure if addressable item refers to whole function or specific address
     * @param wholeFunciton
     */
    void setWholeFunction(bool wholeFunciton);
public slots:
    void setOffset(RVA offset);
    void setTarget(RVA offset, QString name = QString());
    void clearTarget();
    void toggleBreakpointAction(bool enabled);
signals:
    void xrefsTriggered();

private:
    void onActionCopyAddress() const;
    void onActionShowXrefs();
    void onActionAddComment();
    void onActionToggleBreakpoint() const;

    virtual void aboutToShowSlot();

    QMenu *pluginMenu;
    QAction *pluginMenuAction;
    MainWindow *mainWindow;
    Session *session;

    RVA offset;
    bool hasTarget = false;

protected:
    void setHasTarget(bool hasTarget);
    QAction *actionShowInMenu;
    QAction *actionCopyAddress;
    QAction *actionShowXrefs;
    QAction *actionAddComment;
    QAction *actionToggleBreakpoint;

    QString name;
    bool wholeFunction = false;
    bool breakpointActionEnabled = false;
};
#endif // ADDRESSABLEITEMCONTEXTMENU_H
