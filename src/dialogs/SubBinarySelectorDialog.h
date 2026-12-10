#ifndef SUBBINARYSELECTORDIALOG_H
#define SUBBINARYSELECTORDIALOG_H

#include "core/CutterDescriptions.h"

#include <QDialog>
#include <QList>

#include <memory>

namespace Ui {
class SubBinarySelectorDialog;
}

/**
 * @brief Dialog that lets the user pick one binary from a container file
 * (e.g. a fat Mach-O) that holds several binaries, or the entire file as raw data.
 */
class SubBinarySelectorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SubBinarySelectorDialog(const QString &filename,
                                     const QList<SubBinaryDescription> &subBinaries,
                                     QWidget *parent = nullptr);
    ~SubBinarySelectorDialog();

    /**
     * @brief The binary the user picked. Only valid after exec() returned Accepted and when
     * isEntireFileSelected() is false.
     */
    SubBinaryDescription getSelectedSubBinary() const;

    /**
     * @brief Whether the user picked the entire file, to be opened as raw data without parsing
     * any of the binaries.
     */
    bool isEntireFileSelected() const;

    /**
     * @brief Text identifying a binary across files.
     *
     * Follows format of `obs` command: arch_bits_machine
     */
    static QString subBinaryKey(const SubBinaryDescription &subBinary);

public slots:
    void accept() override;

private:
    std::unique_ptr<Ui::SubBinarySelectorDialog> ui;
    QList<SubBinaryDescription> subBinaries;
};

#endif // SUBBINARYSELECTORDIALOG_H
