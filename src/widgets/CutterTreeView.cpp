#include "CutterTreeView.h"

#include "ui_CutterTreeView.h"

#include <QGuiApplication>

QString CutterItemDelegate::displayText(const QVariant &value, const QLocale &locale) const
{
    QString text = QStyledItemDelegate::displayText(value, locale);
    if (text.isEmpty() || !QGuiApplication::isRightToLeft()) {
        return text;
    }
    // The direction of each item comes from its own text, not from the layout of the window
    static const QChar firstStrongIsolate(0x2068);
    static const QChar popDirectionalIsolate(0x2069);
    return firstStrongIsolate + text + popDirectionalIsolate;
}

CutterTreeView::CutterTreeView(QWidget *parent) : QTreeView(parent), ui(new Ui::CutterTreeView())
{
    ui->setupUi(this);
    applyCutterStyle(this);
}

CutterTreeView::~CutterTreeView() {}

void CutterTreeView::applyCutterStyle(QTreeView *view)
{
    view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view->setUniformRowHeights(true);
    view->setItemDelegate(new CutterItemDelegate(view));
}
