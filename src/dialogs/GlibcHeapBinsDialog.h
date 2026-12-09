#ifndef GLIBCHEAPBINSDIALOG_H
#define GLIBCHEAPBINSDIALOG_H

#include <QAbstractTableModel>
#include <QDialog>

#include <HeapBinsGraphView.h>
#include <memory>

class Session;

namespace Ui {
class GlibcHeapBinsDialog;
}

class BinsModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit BinsModel(Session *session, RVA arena_addr, QObject *parent = nullptr);
    enum Column : ut8 {
        TypeColumn = 0,
        BinNumColumn,
        FdColumn,
        BkColumn,
        CountColumn,
        SizeColumn,
        ColumnCount
    };
    void reload();
    int rowCount(const QModelIndex &parent) const override;
    int columnCount(const QModelIndex &parent) const override;
    void clearData();
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    RVA arenaAddr = 0;
    RzList *getChunks(int index);
    QString getBinMessage(int index);
    QVector<RzHeapBin *> values;

private:

private:
    Session *session;
};

/**
 * @brief Dialog for inspecting glibc heap bins
 */
class GlibcHeapBinsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit GlibcHeapBinsDialog(Session *session, RVA i, MainWindow *main, QWidget *parent);
    ~GlibcHeapBinsDialog();
    void onCurrentChanged(const QModelIndex &current, const QModelIndex &prev);
    void setChainInfo(int index);
    void setGraphView(int index);
private slots:
    void showHeapInfoDialog();

private:
    std::unique_ptr<Ui::GlibcHeapBinsDialog> ui;
    RVA mState;
    BinsModel *binsModel {};
    HeapBinsGraphView *graphView;
    MainWindow *main;

private:
    Session *session;
};

#endif // GLIBCHEAPBINSDIALOG_H
