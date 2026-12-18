#ifndef BREAKPOINTWIDGET_H
#define BREAKPOINTWIDGET_H

#include "AddressableItemModel.h"
#include "CutterDockWidget.h"
#include "core/sessions/Session.h"

#include <QAbstractListModel>
#include <QSortFilterProxyModel>

#include <memory>

class MainWindow;
class QTreeWidget;

namespace Ui {
class BreakpointWidget;
}

class MainWindow;
class QTreeWidgetItem;
class BreakpointWidget;

class BreakpointModel : public AddressableItemModel<QAbstractListModel>
{
    Q_OBJECT

    friend BreakpointWidget;

private:
    QList<BreakpointDescription> breakpoints;

public:
    enum Column {
        AddrColumn = 0,
        NameColumn,
        TypeColumn,
        TraceColumn,
        EnabledColumn,
        CommentColumn,
        ColumnCount
    };
    enum Role { BreakpointDescriptionRole = Qt::UserRole };

    BreakpointModel(Session *session, QObject *parent = nullptr);

    void refresh();

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    RVA address(const QModelIndex &index) const override;

private:
    Session *session;
};

class BreakpointProxyModel : public AddressableFilterProxyModel
{
    Q_OBJECT

public:
    BreakpointProxyModel(BreakpointModel *sourceModel, QObject *parent = nullptr);
};

/**
 * @brief Widget for seeing/editing all breakpoints
 */
class BreakpointWidget : public CutterDockWidget
{
    Q_OBJECT

public:
    explicit BreakpointWidget(Session *session, MainWindow *main);
    ~BreakpointWidget();

private slots:
    void delBreakpoint();
    void toggleBreakpoint();
    void editBreakpoint();
    void addBreakpointDialog();
    void refreshBreakpoint();

private:
    std::unique_ptr<Ui::BreakpointWidget> ui;

    BreakpointModel *breakpointModel;
    BreakpointProxyModel *breakpointProxyModel;
    QAction *actionDelBreakpoint = nullptr;
    QAction *actionToggleBreakpoint = nullptr;
    QAction *actionEditBreakpoint = nullptr;

    void setScrollMode();
    QVector<RVA> getSelectedAddresses() const;

    RefreshDeferrer *refreshDeferrer;
    bool editing = false;
};

#endif // BREAKPOINTWIDGET_H
