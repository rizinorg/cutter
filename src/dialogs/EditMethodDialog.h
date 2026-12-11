#ifndef EDITMETHODDIALOG_H
#define EDITMETHODDIALOG_H

#include "CutterDescriptions.h"

#include <QDialog>
#include <QLabel>

#include <memory>

class Session;

namespace Ui {
class EditMethodDialog;
}

class QComboBox;

/**
 * @brief Dialog for creating and editing class methods
 */
class EditMethodDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @param classFixed whether the user should be able to change the class. If false, a QComboBox
     * will be shown, otherwise a plain QLabel.
     */
    explicit EditMethodDialog(Session *session, bool classFixed, QWidget *parent = nullptr);
    ~EditMethodDialog();

    void setClass(const QString &className);
    void setMethod(const AnalysisMethodDescription &desc);

    QString getClass() const;
    AnalysisMethodDescription getMethod() const;

    /**
     * @brief Helper function to display the dialog
     *
     * @param title title of the dialog
     * @param classFixed whether the user should be able to change the class
     * @param className initial class name, will be overwritten if the user changed the class
     * @param desc initial data for the method information
     * @return whether the dialog was accepted by the user
     */
    static bool showDialog(Session *session, const QString &title, bool classFixed,
                           QString *className, AnalysisMethodDescription *desc,
                           QWidget *parent = nullptr);

    /**
     * @brief Show the dialog to add a new method in a given class
     */
    static void newMethod(Session *session, QString className = nullptr,
                          const QString &meth = QString(), QWidget *parent = nullptr);

    /**
     * @brief Show the dialog to edit a given method of a given class
     */
    static void editMethod(Session *session, const QString &className, const QString &meth,
                           QWidget *parent = nullptr);

private slots:
    void onButtonBoxAccepted();
    void onButtonBoxRejected();

    void updateVirtualUI();
    void validateInput();
    void updateName();
    void updateAutoRenameEnabled();

private:
    std::unique_ptr<Ui::EditMethodDialog> ui;

    QComboBox *classComboBox = nullptr;
    QLabel *classLabel = nullptr;
    /**
     * This will only be used when the dialog was created with classFixed = true in order to
     * remember the class name.
     */
    QString fixedClass;

    bool inputValid();
    static QString convertRealNameToName(const QString &realName);

private:
    Session *session;
};

#endif // EDITMETHODDIALOG_H
