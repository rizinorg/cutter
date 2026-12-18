#include "IOModesController.h"

#include "core/sessions/Session.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMessageBox>
#include <QObject>
#include <QPushButton>
#include <qwidget.h>

IOModesController::IOModesController(Session *session, QWidget *parentWindow)
    : QObject(parentWindow), session(session), parentWindow(parentWindow)
{
}

bool IOModesController::canWrite()
{
    return LOCK(session, { return rizin->isIOCacheEnabled(); })
            || LOCK(session, { return rizin->isWriteModeEnabled(); });
}

IOModesController::Mode IOModesController::getIOMode()
{
    if (LOCK(session, { return rizin->isWriteModeEnabled(); })) {
        return Mode::WRITE;
    } else if (LOCK(session, { return rizin->isIOCacheEnabled(); })) {
        return Mode::CACHE;
    } else {
        return Mode::READ_ONLY;
    }
}

void IOModesController::setIOMode(IOModesController::Mode mode)
{
    switch (mode) {
    case Mode::READ_ONLY:
        if (askCommitUnsavedChanges()) {
            LOCK(session, { rizin->setWriteMode(false); });
        }
        break;
    case Mode::CACHE:
        LOCK(session, { return rizin->setIOCache(true); });
        break;
    case Mode::WRITE:
        if (askCommitUnsavedChanges()) {
            LOCK(session, { rizin->setWriteMode(true); });
        }
        break;
    }
}

bool IOModesController::prepareForWriting()
{
    if (canWrite()) {
        return true;
    }

    QMessageBox msgBox(parentWindow);
    msgBox.setIcon(QMessageBox::Icon::Critical);
    msgBox.setWindowTitle(QObject::tr("Write error"));
    msgBox.setText(QObject::tr(
            "Your file is opened in read-only mode. "
            "Editing is only available when the file is opened in either Write or Cache modes.\n\n"
            "WARNING: In Write mode, any changes will be committed to the file on disk. "
            "For safety, please consider using Cache mode and then commit the changes manually "
            "via File -> Commit modifications to disk."));
    msgBox.addButton(QObject::tr("Cancel"), QMessageBox::RejectRole);
    const QAbstractButton *reopenButton =
            msgBox.addButton(QObject::tr("Reopen in Write mode"), QMessageBox::YesRole);
    const QAbstractButton *iocacheButton =
            msgBox.addButton(QObject::tr("Enable Cache mode"), QMessageBox::YesRole);

    msgBox.exec();

    if (msgBox.clickedButton() == reopenButton) {
        LOCK(session, { rizin->setWriteMode(true); });
    } else if (msgBox.clickedButton() == iocacheButton) {
        LOCK(session, { rizin->setIOCache(true); });
    } else {
        return false;
    }
    return true;
}

bool IOModesController::askCommitUnsavedChanges()
{
    // Check if there are uncommitted changes
    if (!LOCK(session, { return rizin->hasUncommitedChanges(); })) {
        const QMessageBox::StandardButton ret = QMessageBox::question(
                parentWindow, QObject::tr("Uncommitted changes"),
                QObject::tr("It seems that you have changes or patches that are not committed to "
                            "the file.\n"
                            "Do you want to commit them now?"),
                (QMessageBox::StandardButtons)(QMessageBox::Save | QMessageBox::Discard
                                               | QMessageBox::Cancel));
        if (ret == QMessageBox::Save) {
            LOCK(session, { rizin->commitWriteCache(); });
        } else if (ret == QMessageBox::Discard) {
            LOCK(session, { rizin->resetWriteCache(); });
            emit session->refreshCodeViews();
        } else if (ret == QMessageBox::Cancel) {
            return false;
        }
    }

    return true;
}
