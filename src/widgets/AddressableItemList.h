#ifndef ADDRESSABLE_ITEM_LIST_H
#define ADDRESSABLE_ITEM_LIST_H

#include "CutterDockWidget.h"
#include "CutterTreeView.h"
#include "common/AddressableItemModel.h"
#include "core/sessions/Session.h"
#include "menus/AddressableItemContextMenu.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QMenu>
#include <QSortFilterProxyModel>

class MainWindow;

/**
 * @brief A generic template class for list like widgets whose items correspond to specific memory
 * addresses
 */
template<class BaseListWidget = CutterTreeView>
class AddressableItemList : public BaseListWidget
{
    // To hide the "hides overloaded virtual function" warning
    using BaseListWidget::setModel;

    static_assert(std::is_base_of<QAbstractItemView, BaseListWidget>::value,
                  "ParentModel needs to inherit from QAbstractItemView");

public:
    explicit AddressableItemList(QWidget *parent = nullptr) : BaseListWidget(parent)
    {
        this->connect(this, &QWidget::customContextMenuRequested, this,
                      &AddressableItemList<BaseListWidget>::showItemContextMenu);
        this->setContextMenuPolicy(Qt::CustomContextMenu);
        this->connect(this, &QAbstractItemView::activated, this,
                      &AddressableItemList<BaseListWidget>::onItemActivated);
    }

    void setModel(AddressableItemModelI *addressableItemModel)
    {
        this->addressableModel = addressableItemModel;

        BaseListWidget::setModel(this->addressableModel->asItemModel());

        this->connect(this->selectionModel(), &QItemSelectionModel::currentChanged, this,
                      &AddressableItemList<BaseListWidget>::onSelectedItemChanged);
    }
    void setMainWindow(Session *session, MainWindow *mainWindow)
    {
        this->mainWindow = mainWindow;
        this->session = session;
        setItemContextMenu(new AddressableItemContextMenu(session, this, mainWindow));
        this->addActions(this->getItemContextMenu()->actions());
    }

    AddressableItemContextMenu *getItemContextMenu() { return itemContextMenu; }
    void setItemContextMenu(AddressableItemContextMenu *menu)
    {
        if (itemContextMenu != menu && itemContextMenu) {
            itemContextMenu->deleteLater();
        }
        itemContextMenu = menu;
    }

    /**
     * If this is set to true, the context menu will also be shown if no item
     * is currently selected.
     */
    void setShowItemContextMenuWithoutAddress(bool val) { showItemContextMenuWithoutAddress = val; }

protected:
    virtual void showItemContextMenu(const QPoint &pt)
    {
        if (!itemContextMenu) {
            return;
        }
        auto index = this->currentIndex();
        if (index.isValid()) {
            auto offset = addressableModel->address(index);
            auto name = addressableModel->name(index);
            itemContextMenu->setTarget(offset, name);
        } else {
            if (!showItemContextMenuWithoutAddress) {
                return;
            }
            itemContextMenu->clearTarget();
        }
        itemContextMenu->exec(this->mapToGlobal(pt));
    }

    virtual void onItemActivated(const QModelIndex &index)
    {
        if (!index.isValid()) {
            return;
        }

        auto offset = addressableModel->address(index);
        session->seekAndShow(offset);
    }
    virtual void onSelectedItemChanged(const QModelIndex &index) { updateMenuFromItem(index); }
    void updateMenuFromItem(const QModelIndex &index)
    {
        if (index.isValid()) {
            auto offset = addressableModel->address(index);
            auto name = addressableModel->name(index);
            itemContextMenu->setTarget(offset, name);
        } else {
            itemContextMenu->clearTarget();
        }
    }

private:
    bool showItemContextMenuWithoutAddress = false;
    AddressableItemModelI *addressableModel = nullptr;
    AddressableItemContextMenu *itemContextMenu = nullptr;
    MainWindow *mainWindow = nullptr;
    Session *session = nullptr;
};

/**
 * @brief Type alias for the default CutterTreeView-based AddressableItemList,
 * used in .ui files where class names cannot contain template syntax (<>).
 */
using AddressableItemListView = AddressableItemList<CutterTreeView>;

#endif // ADDRESSABLE_ITEM_LIST_H