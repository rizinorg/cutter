#include "SubBinarySelectorDialog.h"

#include "common/Configuration.h"
#include "common/Helpers.h"
#include "ui_SubBinarySelectorDialog.h"

#include <QApplication>
#include <QFileInfo>
#include <QListWidgetItem>
#include <QLocale>
#include <QPainter>
#include <QStyledItemDelegate>

#include <algorithm>

namespace {

enum Role : ut16 { SubtitleRole = Qt::UserRole, SizeRole, ListIndexRole };

/**
 * @brief index (@ref Role::ListIndexRole) of the entry that opens the entire file
 */
constexpr int entireFileIndex = -1;

/**
 * @brief Saved by @ref Configuration::setLastSubBinary() when the entire file was picked
 */
const QString entireFileKey = QStringLiteral("entire");

/**
 * @brief Human readable size, e.g. "1.5 MiB"
 */
QString formatSize(const QLocale &locale, qint64 bytes)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 10, 0)
    return locale.formattedDataSize(bytes);
#else
    Q_UNUSED(locale)
    return qhelpers::formatByteCount(static_cast<ut64>(bytes));
#endif
}

/**
 * @brief Name to show for a binary, the machine (e.g. arm64e) is more specific than the arch
 */
QString subBinaryTitle(const QString &arch, const QString &machine)
{
    return machine.isEmpty() ? arch : machine;
}

/**
 * @brief Delegate for @ref SubBinarySelectorDialog
 */
class SubBinaryDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        const QWidget *widget = opt.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();

        // background and selection only, the text is drawn below
        opt.text.clear();
        if (isEntireFile(index)) {
            opt.rect.setTop(opt.rect.top() + separatorSpace);
        }
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

        const bool selected = opt.state & QStyle::State_Selected;
        QRect rect = option.rect.adjusted(margin, margin, -margin, -margin);
        if (isEntireFile(index)) {
            // line separating it from the binaries, outside of the selection highlight
            painter->save();
            QColor lineColor = opt.palette.color(QPalette::Text);
            lineColor.setAlphaF(0.2);
            painter->setPen(lineColor);
            const int y = option.rect.top() + separatorSpace / 2;
            painter->drawLine(option.rect.left() + margin, y, option.rect.right() - margin, y);
            painter->restore();
            rect.setTop(rect.top() + separatorSpace);
        }
        const QFont titleFont = this->titleFont(option.font);
        const QFont detailFont = this->detailFont(option.font);
        const int titleHeight = QFontMetrics(titleFont).height();

        QStyleOptionButton radio;
        if (widget) {
            radio.initFrom(widget);
        }
        const int indicatorWidth = style->pixelMetric(QStyle::PM_ExclusiveIndicatorWidth);
        const int indicatorHeight = style->pixelMetric(QStyle::PM_ExclusiveIndicatorHeight);
        radio.rect = QRect(rect.left(), rect.top() + (titleHeight - indicatorHeight) / 2,
                           indicatorWidth, indicatorHeight);
        radio.state = QStyle::State_Enabled | (selected ? QStyle::State_On : QStyle::State_Off);
        style->drawPrimitive(QStyle::PE_IndicatorRadioButton, &radio, painter, widget);

        const QPalette::ColorGroup group =
                opt.state & QStyle::State_Active ? QPalette::Active : QPalette::Inactive;
        const QColor textColor =
                opt.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text);
        QColor detailColor = textColor;
        detailColor.setAlphaF(0.65);

        const int textLeft = rect.left() + indicatorWidth + spacing;
        const QString size = index.data(SizeRole).toString();
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
        const int sizeWidth = QFontMetrics(detailFont).horizontalAdvance(size);
#else
        const int sizeWidth = QFontMetrics(detailFont).width(size);
#endif
        const QRect titleRect(textLeft, rect.top(), rect.right() - textLeft - sizeWidth - spacing,
                              titleHeight);
        const QRect detailRect(textLeft, rect.top() + titleHeight, rect.right() - textLeft,
                               QFontMetrics(detailFont).height());

        painter->save();
        painter->setPen(textColor);
        painter->setFont(titleFont);
        painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(titleFont).elidedText(index.data().toString(),
                                                             Qt::ElideRight, titleRect.width()));
        painter->setPen(detailColor);
        painter->setFont(detailFont);
        painter->drawText(QRect(rect.right() - sizeWidth, rect.top(), sizeWidth, titleHeight),
                          Qt::AlignRight | Qt::AlignVCenter, size);
        painter->drawText(detailRect, Qt::AlignLeft | Qt::AlignVCenter,
                          index.data(SubtitleRole).toString());
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int height = QFontMetrics(titleFont(option.font)).height()
                + QFontMetrics(detailFont(option.font)).height() + 2 * margin
                + (isEntireFile(index) ? separatorSpace : 0);
        return { QStyledItemDelegate::sizeHint(option, index).width(), height };
    }

private:
    static constexpr int margin = 6;
    static constexpr int spacing = 8;
    static constexpr int separatorSpace = 9;

    static bool isEntireFile(const QModelIndex &index)
    {
        return index.data(ListIndexRole).toInt() == entireFileIndex;
    }

    static QFont titleFont(QFont font)
    {
        font.setBold(true);
        return font;
    }

    static QFont detailFont(QFont font)
    {
        font.setPointSizeF(font.pointSizeF() * 0.9);
        return font;
    }
};

} // namespace

SubBinarySelectorDialog::SubBinarySelectorDialog(const QString &filename,
                                                 const QList<SubBinaryDescription> &subBinaries,
                                                 QWidget *parent)
    : QDialog(parent), ui(new Ui::SubBinarySelectorDialog), subBinaries(subBinaries)
{
    ui->setupUi(this);

    ui->infoLabel->setText(tr("<b>%1</b> contains %2 binaries. Select the one to load:")
                                   .arg(QFileInfo(filename).fileName().toHtmlEscaped())
                                   .arg(subBinaries.size()));

    ui->binariesList->setItemDelegate(new SubBinaryDelegate(ui->binariesList));
    const QLocale locale;
    for (int i = 0; i < subBinaries.size(); i++) {
        const SubBinaryDescription &bin = subBinaries.at(i);
        auto *item = new QListWidgetItem(subBinaryTitle(bin.arch, bin.machine));
        item->setData(SubtitleRole,
                      tr("%1 · %2-bit · %3 endian")
                              .arg(bin.arch)
                              .arg(bin.bits)
                              .arg(bin.bigEndian ? tr("big") : tr("little")));
        item->setData(SizeRole, formatSize(locale, static_cast<qint64>(bin.size)));
        item->setData(ListIndexRole, i);
        item->setToolTip(tr("Offset %1, %2 bytes")
                                 .arg(rzAddressString(bin.offset))
                                 .arg(locale.toString(static_cast<qulonglong>(bin.size))));
        ui->binariesList->addItem(item);
    }

    auto *entireFile = new QListWidgetItem(tr("Entire file"));
    entireFile->setData(SubtitleRole, tr("raw bytes, no binary parsing"));
    entireFile->setData(SizeRole, formatSize(locale, QFileInfo(filename).size()));
    entireFile->setData(ListIndexRole, entireFileIndex);
    entireFile->setToolTip(tr("Open the whole container like `rizin -n`, with every binary's bytes "
                              "at their offset in the file"));
    ui->binariesList->addItem(entireFile);

    // Preselect what was picked last time
    const QString lastKey = Config()->getLastSubBinary();
    int preselectedRow = 0;
    if (lastKey == entireFileKey) {
        preselectedRow = subBinaries.size();
    } else {
        const auto preselected =
                std::find_if(subBinaries.begin(), subBinaries.end(),
                             [&](const auto &bin) { return subBinaryKey(bin) == lastKey; });
        if (preselected != subBinaries.end()) {
            preselectedRow = int(preselected - subBinaries.begin());
        }
    }
    ui->binariesList->setCurrentRow(preselectedRow);
    ui->binariesList->setFocus();

    // Double-clicking a binary picks it, same as selecting it and pressing Open.
    connect(ui->binariesList, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

SubBinarySelectorDialog::~SubBinarySelectorDialog() {}

SubBinaryDescription SubBinarySelectorDialog::getSelectedSubBinary() const
{
    const QListWidgetItem *item = ui->binariesList->currentItem();
    int i = item ? item->data(ListIndexRole).toInt() : 0;
    if (i < 0 || i >= subBinaries.size()) {
        i = 0;
    }
    return subBinaries.at(i);
}

bool SubBinarySelectorDialog::isEntireFileSelected() const
{
    const QListWidgetItem *item = ui->binariesList->currentItem();
    return item && item->data(ListIndexRole).toInt() == entireFileIndex;
}

QString SubBinarySelectorDialog::subBinaryKey(const SubBinaryDescription &subBinary)
{
    return QStringLiteral("%1_%2_%3")
            .arg(subBinary.arch)
            .arg(subBinary.bits)
            .arg(subBinary.machine);
}

void SubBinarySelectorDialog::accept()
{
    Config()->setLastSubBinary(isEntireFileSelected() ? entireFileKey
                                                      : subBinaryKey(getSelectedSubBinary()));
    QDialog::accept();
}
