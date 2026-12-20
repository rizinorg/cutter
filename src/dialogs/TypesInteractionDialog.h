#ifndef TYPESINTERACTIONDIALOG_H
#define TYPESINTERACTIONDIALOG_H

#include <QDialog>

#include <memory>

class Session;

namespace Ui {
class TypesInteractionDialog;
}

class QSyntaxHighlighter;

/**
 * @brief A dialog for adding or editing C-style data types (structs, enums, unions)
 */
class TypesInteractionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit TypesInteractionDialog(Session *session, QWidget *parent = nullptr,
                                    bool readOnly = false);
    ~TypesInteractionDialog();
    /**
     * @brief Fill the Dialog's TextEdit object with the content
     * passed to the function. The content will most likely be a C
     * representation of a Type.
     * @param content - The content which should be in the TextEdit object.
     * most likely will be a C representation of a Type.
     * @param readonly - Will be set as "true" for viewing mode
     */
    void fillTextArea(const QString &content);

    /**
     * @brief Set the name of the type that is going to be changed
     * @param name - name of the type
     */
    void setTypeName(QString name);

private slots:
    /**
     * @brief Executed when the user clicks the selectFileButton
     * Opens a File Dialog from where the user can select a file from where
     * the types will be loaded.
     */
    void onSelectFileButtonClicked();

    /**
     * @brief Executed whenever the text inside the textbox changes
     * When the text box is empty, the OK button is disabled.
     */
    void onPlainTextEditTextChanged();

    /**
     * @brief done Closes the dialog and sets its result code to r
     * @param r The value which will be returned by exec()
     */
    void done(int r) override;

private:
    std::unique_ptr<Ui::TypesInteractionDialog> ui;
    QSyntaxHighlighter *syntaxHighLighter;
    QString typeName;

signals:
    /**
     * @brief Emitted when new types are loaded
     */
    void newTypesLoaded();

private:
    Session *session;
};

#endif // TYPESINTERACTIONDIALOG_H
