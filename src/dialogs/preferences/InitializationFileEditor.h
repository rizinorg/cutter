#ifndef INITIALIZATIONFILEEDITOR_H
#define INITIALIZATIONFILEEDITOR_H

#include <QDialog>
#include <QPushButton>

#include <memory>

class Session;
class PreferencesDialog;

namespace Ui {
class InitializationFileEditor;
}

/**
 * @brief An editor for Cutter initialization script
 */
class InitializationFileEditor : public QDialog
{
    Q_OBJECT

public:
    explicit InitializationFileEditor(Session *session, PreferencesDialog *dialog);
    ~InitializationFileEditor();
    void saveCutterRC();
    void executeCutterRC();

private:
    std::unique_ptr<Ui::InitializationFileEditor> ui;

private:
    Session *session;
};

#endif // INITIALIZATIONFILEEDITOR_H
