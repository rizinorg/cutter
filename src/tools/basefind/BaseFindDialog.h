#ifndef BASEFIND_DIALOG_H
#define BASEFIND_DIALOG_H

#include "core/sessions/Session.h"

#include <QDialog>
#include <QListWidgetItem>

#include <memory>

class Session;

namespace Ui {
class BaseFindDialog;
}

/**
 * @brief Dialog for configuring and launching the BaseFind analysis
 */
class BaseFindDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BaseFindDialog(Session *session, QWidget *parent = nullptr);
    ~BaseFindDialog();

    RzThreadNCores getNCores() const;
    ut32 getPointerSize() const;
    RVA getStartAddress() const;
    RVA getEndAddress() const;
    RVA getAlignment() const;
    ut32 getMinStrLen() const;
    ut32 getMinScore() const;

private slots:
    void onButtonBoxAccepted();
    void onButtonBoxRejected();

private:
    std::unique_ptr<Ui::BaseFindDialog> ui;
    Session *session;
};

#endif // BASEFIND_DIALOG_H
