#ifndef CUTTERTREEVIEW_H
#define CUTTERTREEVIEW_H

#include "core/CutterCommon.h"

#include <QAbstractItemView>
#include <QStyledItemDelegate>
#include <QTreeView>

#include <memory>

namespace Ui {
class CutterTreeView;
}

/**
 * @brief Item delegate that keeps names, addresses and flags readable in right-to-left layouts
 *
 * Without it ".text", "_start" or "r--" are displayed as "text.", "start_" and "--r" when
 * the interface language is written from right to left.
 */
class CUTTER_EXPORT CutterItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QString displayText(const QVariant &value, const QLocale &locale) const override;
};

/**
 * @brief QTreeView wrapper for Cutter for default style and functionality
 */
class CUTTER_EXPORT CutterTreeView : public QTreeView
{
    Q_OBJECT

public:
    explicit CutterTreeView(QWidget *parent = nullptr);
    ~CutterTreeView();

    static void applyCutterStyle(QTreeView *view);

private:
    std::unique_ptr<Ui::CutterTreeView> ui;
};

#endif // CUTTERTREEVIEW_H
