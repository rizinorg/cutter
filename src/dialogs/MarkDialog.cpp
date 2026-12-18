#include "MarkDialog.h"

#include "CutterCommon.h"
#include "core/sessions/Session.h"
#include "ui_MarkDialog.h"

#include <QColorDialog>
#include <QMessageBox>
#include <QRegularExpressionValidator>

#include <algorithm>
#include <utility>

namespace {

bool markExists(Session *session, const QString &name)
{
    const QList<MarkDescription> marks = LOCK(session, { return rizin->getMarks(); });
    return std::any_of(marks.begin(), marks.end(),
                       [&name](const MarkDescription &mark) { return mark.name == name; });
}

} // namespace

MarkDialog::MarkDialog(Session *session, RVA start, RVA end, QWidget *parent, QString name)
    : QDialog(parent),
      ui(new Ui::MarkDialog),
      markName(std::move(name)),
      markFrom(start),
      markTo(end),
      markColor(Qt::black),
      markComment(""),
      edit(false),
      session(session)
{
    ui->setupUi(this);

    if (!markName.isEmpty()) {
        // Editing existing Mark
        setWindowTitle("Edit Mark");
        auto rizin = session->lock();
        RzCore *core = rizin.core();
        const RzMarkItem *mark = rz_mark_get(core->marks, markName.toStdString().c_str());
        if (mark) {
            markFrom = mark->from;
            markTo = mark->to;
            markColor = QColor(mark->color);
            markComment = mark->comment;
        }
        edit = true;
    } else {
        // Creating new Mark
        setWindowTitle("Add Mark");
        markName = QString("%1_%2").arg(rzAddressString(markFrom), rzAddressString(markTo));
    }

    ui->startAddressEdit->setText(rzAddressString(markFrom));
    ui->endAddressEdit->setText(rzAddressString(markTo));
    ui->nameEdit->setText(markName);
    ui->commentEdit->setText(markComment);
    ui->colorDisplay->setStyleSheet(colorToStyle(markColor));

    auto hexValidator =
            new QRegularExpressionValidator(QRegularExpression("(?:0[xX])?[0-9a-fA-F]+"), this);
    ui->startAddressEdit->setValidator(hexValidator);
    ui->endAddressEdit->setValidator(hexValidator);

    connect(ui->colorButton, &QPushButton::clicked, this, &MarkDialog::onPickColor);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &MarkDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &MarkDialog::reject);
}

void MarkDialog::accept()
{
    bool ok = false;
    markFrom = ui->startAddressEdit->text().toULongLong(&ok, 16);
    if (!ok) {
        QMessageBox::warning(this, tr("Invalid Input"),
                             tr("Starting address is not a valid hexadecimal number"));
        return;
    }
    markTo = ui->endAddressEdit->text().toULongLong(&ok, 16);
    if (!ok) {
        QMessageBox::warning(this, tr("Invalid Input"),
                             tr("Ending address is not a valid hexadecimal number"));
        return;
    }
    if (markFrom > markTo) {
        QMessageBox::warning(this, tr("Invalid Input"),
                             tr("Starting address cannot be greater than ending address"));
        return;
    }

    const QString name = ui->nameEdit->text();
    if (name.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid Input"), tr("Name cannot be empty"));
        return;
    }
    const bool nameChanged = !edit || name != markName;
    if (nameChanged && markExists(session, name)) {
        QMessageBox::warning(this, tr("Invalid Input"),
                             tr("A mark named '%1' already exists").arg(name));
        return;
    }
    if (edit && name != markName) {
        LOCK(session, { return rizin->delMark(markName); }); // Delete the old mark
    }

    markName = name;
    markComment = ui->commentEdit->toPlainText();
    LOCK(session, { rizin->addMark(markFrom, markTo, markName, markComment, markColor); });

    QDialog::accept();
}

MarkDialog::~MarkDialog() {}

void MarkDialog::onPickColor()
{
    const QColor c = QColorDialog::getColor(markColor, this, tr("Pick Background Color"));
    if (c.isValid()) {
        markColor = c;
        ui->colorDisplay->setStyleSheet(colorToStyle(markColor));
    }
}

QString MarkDialog::colorToStyle(const QColor &color)
{
    return QString("background-color: rgba(%1, %2, %3, %4);")
            .arg(color.red())
            .arg(color.green())
            .arg(color.blue())
            .arg(markAlphaF);
}
