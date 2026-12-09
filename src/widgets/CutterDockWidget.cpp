#include "CutterDockWidget.h"

#include "core/MainWindow.h"
#include "shortcuts/ShortcutManager.h"

#include <QApplication>
#include <QEvent>
#include <QShortcut>

CutterDockWidget::CutterDockWidget(MainWindow *parent, QAction *)
    : CutterDockWidget(parent->getSession(), parent)
{
}

CutterDockWidget::CutterDockWidget(MainWindow *parent)
    : CutterDockWidget(parent->getSession(), parent)
{
}

CutterDockWidget::CutterDockWidget(Session *session, MainWindow *parent)
    : QDockWidget(parent), mainWindow(parent), session(session)
{
    // Install event filter to catch redraw widgets when needed
    installEventFilter(this);
    updateIsVisibleToUser();
    connect(toggleViewAction(), &QAction::triggered, this, &QWidget::raise);
}

bool CutterDockWidget::event(QEvent *event)
{

    if (event->type() == QEvent::Move || event->type() == QEvent::MouseMove) {

        const Qt::KeyboardModifiers mods = QApplication::keyboardModifiers();
        const Qt::KeyboardModifier mod =
                Shortcuts()->convertKeyToModifer(Shortcuts()->getKeySequence("Docking.toggle"));

        if (mods & mod) {
            setAllowedAreas(Qt::NoDockWidgetArea);
        } else {
            setAllowedAreas(Qt::AllDockWidgetAreas);
        }
    }
    return QDockWidget::event(event);
}

CutterDockWidget::~CutterDockWidget() = default;

bool CutterDockWidget::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::ZOrderChange
        || event->type() == QEvent::Paint || event->type() == QEvent::Close
        || event->type() == QEvent::Show || event->type() == QEvent::Hide) {
        updateIsVisibleToUser();
    }
    return QDockWidget::eventFilter(object, event);
}

QVariantMap CutterDockWidget::serializeViewProprties()
{
    return {};
}

void CutterDockWidget::deserializeViewProperties(const QVariantMap &) {}

void CutterDockWidget::ignoreVisibilityStatus(bool ignore)
{
    this->ignoreVisibility = ignore;
    updateIsVisibleToUser();
}

void CutterDockWidget::raiseMemoryWidget()
{
    show();
    raise();
    widgetToFocusOnRaise()->setFocus(Qt::FocusReason::TabFocusReason);
}

void CutterDockWidget::toggleDockWidget(bool show)
{
    if (!show) {
        this->hide();
    } else {
        this->show();
        this->raise();
    }
}

QWidget *CutterDockWidget::widgetToFocusOnRaise()
{
    return this;
}

void CutterDockWidget::updateIsVisibleToUser()
{
    // Check if the user can actually see the widget.
    const bool visibleToUser = isVisible() && !visibleRegion().isEmpty() && !ignoreVisibility;
    if (visibleToUser == isVisibleToUserCurrent) {
        return;
    }
    isVisibleToUserCurrent = visibleToUser;
    if (isVisibleToUserCurrent) {
        emit becameVisibleToUser();
    }
}

void CutterDockWidget::closeEvent(QCloseEvent *event)
{
    QDockWidget::closeEvent(event);
    if (isTransient) {
        if (mainWindow) {
            mainWindow->removeWidget(this);
        }

        // remove parent, otherwise dock layout may still decide to use this widget which is about
        // to be deleted
        setParent(nullptr);

        deleteLater();
    }

    emit closed();
}

QString CutterDockWidget::getDockNumber()
{
    auto name = this->objectName();
    if (name.contains(';')) {
        auto parts = name.split(';');
        if (parts.size() >= 2) {
            return parts[1];
        }
    }
    return QString();
}
