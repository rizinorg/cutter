#pragma once

#include "CutterDescriptions.h"

#include <QDialog>

#include <memory>

class Session;

namespace Ui {
class BreakpointsDialog;
}

/**
 * @brief Dialog for creating and editing software or hardware breakpoints
 */
class BreakpointsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BreakpointsDialog(Session *session, bool editMode = false, QWidget *parent = nullptr);
    BreakpointsDialog(Session *session, const BreakpointDescription &editableBreakpoint,
                      QWidget *parent = nullptr);
    BreakpointsDialog(Session *session, RVA address, QWidget *parent = nullptr);
    ~BreakpointsDialog();

    BreakpointDescription getDescription();

    static void createNewBreakpoint(Session *session, RVA address = RVA_INVALID,
                                    QWidget *parent = nullptr);
    static void editBreakpoint(Session *session, const BreakpointDescription &breakpoint,
                               QWidget *parent = nullptr);

private:
    std::unique_ptr<Ui::BreakpointsDialog> ui;
    bool editMode = false;

    void refreshOkButton();
    void onTypeChanged();
    void configureCheckboxRestrictions();
    int getHwPermissions();

private:
    Session *session;
};
