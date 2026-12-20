#ifndef IOMODESCONTROLLER_H
#define IOMODESCONTROLLER_H

#include "core/sessions/Session.h"

#include <qwidget.h>

/**
 * @brief Manages switching between Read-Only, Cache, and Write modes
 *
 * Handles the logic required when changing how Cutter interacts with the underlying file on disk
 */
class Session;

class IOModesController : public QObject

{
    Q_OBJECT
public:
    IOModesController(Session *session, QWidget *parent);
    enum class Mode { READ_ONLY, CACHE, WRITE };
    bool prepareForWriting();
    bool canWrite();
    Mode getIOMode();
    void setIOMode(Mode mode);

public slots:
    bool askCommitUnsavedChanges();

private:
    Session *session;
    QWidget *parentWindow;
};

#endif // IOMODESCONTROLLER_H
