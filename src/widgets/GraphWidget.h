#ifndef GRAPHWIDGET_H
#define GRAPHWIDGET_H

#include "MemoryDockWidget.h"

#include <QLineEdit>

class MainWindow;
class DisassemblerGraphView;

/**
 * @brief Widget holding the main @ref DisassemblerGraphView
 */
class GraphWidget : public MemoryDockWidget
{
    Q_OBJECT

public:
    explicit GraphWidget(Session *session, MainWindow *main);
    ~GraphWidget() override {}

    DisassemblerGraphView *getGraphView() const;

    static QString getWidgetType();

signals:
    void graphClosed();

protected:
    QWidget *widgetToFocusOnRaise() override;

private:
    void closeEvent(QCloseEvent *event) override;

    QString getWindowTitle() const override;
    void prepareHeader();

    DisassemblerGraphView *graphView;
    QLineEdit *header = nullptr;
};

#endif // GRAPHWIDGET_H
