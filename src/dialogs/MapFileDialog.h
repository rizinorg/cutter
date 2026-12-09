#ifndef MAPFILEDIALOG_H
#define MAPFILEDIALOG_H

#include <QDialog>

#include <memory>

class Session;

namespace Ui {
class MapFileDialog;
}

/**
 * @brief Dialog for mapping an external file into the current IO session at a specific memory
 * address
 */
class MapFileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit MapFileDialog(Session *session, QWidget *parent = nullptr);
    ~MapFileDialog();

private slots:
    void onSelectFileButtonClicked();
    void onButtonBoxAccepted();
    void onButtonBoxRejected();

private:
    std::unique_ptr<Ui::MapFileDialog> ui;

private:
    Session *session;
};

#endif // MAPFILEDIALOG_H
