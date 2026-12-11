#ifndef BASEFIND_SEARCH_DIALOG_H
#define BASEFIND_SEARCH_DIALOG_H

#include "core/sessions/Session.h"

#include <QDialog>
#include <QListWidgetItem>
#include <QProgressBar>

#include <memory>

class Session;

namespace Ui {
class BaseFindSearchDialog;
}

/**
 * @brief Dialog displayed while searching in @ref BaseFindDialog
 *
 * Shows progress for each CPU core
 */
class BaseFindSearchDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BaseFindSearchDialog(Session *session, QWidget *parent = nullptr);
    ~BaseFindSearchDialog();

    void show(RzBaseFindOpt *opts);

public slots:
    void onProgress(BasefindCoreStatusDescription status);
    void onCompletion();

signals:
    void cancelSearch();

private slots:
    void onButtonBoxRejected();

private:
    std::vector<QProgressBar *> bars;
    std::unique_ptr<Basefind> basefind;
    std::unique_ptr<Ui::BaseFindSearchDialog> ui;
};

#endif // BASEFIND_SEARCH_DIALOG_H
