#ifndef COLORTHEMEEDITDIALOG_H
#define COLORTHEMEEDITDIALOG_H

#include <QDialog>

#include <memory>

class ColorThemeListView;
class DisassemblyWidget;
class Session;

namespace Ui {
class ColorThemeEditDialog;
}

/**
 * @brief Dialog for editing color theme
 */
class ColorThemeEditDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ColorThemeEditDialog(Session *session, QWidget *parent = nullptr);
    ~ColorThemeEditDialog() override;

public slots:
    void accept() override;
    void reject() override;

protected slots:
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    /**
     * @brief Sets @a newColor color for current option.
     * @param newColor
     * New color for current color option.
     */
    void colorOptionChanged(const QColor &newColor);

    /**
     * @brief Changes current theme to edit.
     * @param newTheme
     * Name of new theme.
     */
    void editThemeChanged(const QString &newTheme);

private:
    bool themeWasEdited(const QString &theme) const;

private:
    QList<QString> showAlphaOptions;
    std::unique_ptr<Ui::ColorThemeEditDialog> ui;
    QSignalBlocker configSignalBlocker;
    DisassemblyWidget *previewDisasmWidget;
    ColorThemeListView *colorThemeListView;
    QString colorTheme;

private:
    Session *session;
};

#endif // COLORTHEMEEDITDIALOG_H
