#ifndef EDITINSTRUCTIONDIALOG_H
#define EDITINSTRUCTIONDIALOG_H

#include "CutterDescriptions.h" // IWYU pragma: keep

#include <QDialog>

#include <memory>

class Session;

namespace Ui {
class EditInstructionDialog;
}

enum InstructionEditMode : ut8 { EDIT_NONE, EDIT_BYTES, EDIT_TEXT };

/**
 * @brief Dialog for editing instructions
 */
class EditInstructionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit EditInstructionDialog(Session *session, InstructionEditMode isEditingBytes,
                                   QWidget *parent = nullptr);
    ~EditInstructionDialog();

    QString getInstruction() const;
    void setInstruction(const QString &instruction);
    bool needsNops() const;

private slots:
    void onButtonBoxAccepted();
    void onButtonBoxRejected();

    void updatePreview(const QString &input);

private:
    std::unique_ptr<Ui::EditInstructionDialog> ui;
    // defines if the user is editing bytes or asm
    InstructionEditMode editMode;

private:
    Session *session;
};

#endif // EDITINSTRUCTIONDIALOG_H
