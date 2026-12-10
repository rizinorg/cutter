#include "HexdumpRangeDialog.h"

#include "core/sessions/Session.h"
#include "ui_HexdumpRangeDialog.h"

#include <QPushButton>
#include <QRegularExpressionValidator>

#include <cstdint>

HexdumpRangeDialog::HexdumpRangeDialog(Session *session, QWidget *parent, bool allowEmpty)
    : QDialog(parent), ui(new Ui::HexdumpRangeDialog), allowEmpty(allowEmpty), session(session)
{
    ui->setupUi(this);
    const auto *v =
            new QRegularExpressionValidator(QRegularExpression("(?:0[xX])?[0-9a-fA-F]+"), this);
    ui->lengthLineEdit->setValidator(v);
    ui->startAddressLineEdit->setValidator(v);
    ui->endAddressLineEdit->setValidator(v);

    // subscribe to a text change slot
    connect(ui->startAddressLineEdit, &QLineEdit::textEdited, this,
            &HexdumpRangeDialog::textEdited);
    connect(ui->endAddressLineEdit, &QLineEdit::textEdited, this, &HexdumpRangeDialog::textEdited);
    connect(ui->lengthLineEdit, &QLineEdit::textEdited, this, &HexdumpRangeDialog::textEdited);
    connect(ui->endAddressRadioButton, &QRadioButton::clicked, this,
            &HexdumpRangeDialog::onRadioButtonClicked);
    connect(ui->lengthRadioButton, &QRadioButton::clicked, this,
            &HexdumpRangeDialog::onRadioButtonClicked);
}

HexdumpRangeDialog::~HexdumpRangeDialog() {}

bool HexdumpRangeDialog::empty() const
{
    return emptyRange;
}

RVA HexdumpRangeDialog::getStartAddress() const
{
    return startAddress;
}

RVA HexdumpRangeDialog::getEndAddress() const
{
    return endAddress;
}

bool HexdumpRangeDialog::getEndAddressRadioButtonChecked() const
{
    return ui->endAddressRadioButton->isChecked();
}

bool HexdumpRangeDialog::getLengthRadioButtonChecked() const
{
    return ui->lengthRadioButton->isChecked();
}

void HexdumpRangeDialog::setStartAddress(ut64 start)
{
    ui->startAddressLineEdit->setText(QString("0x%1").arg(start, 0, 16));
}

void HexdumpRangeDialog::openAt(ut64 start)
{
    setStartAddress(start);
    // setText doesn't emit textEdited, without this, OK would use the previous start
    textEdited();
    setModal(false);
    show();
    activateWindow();
    raise();
}

bool HexdumpRangeDialog::validate()
{
    bool warningVisibile = false;
    startAddress = LOCK(session, { return rizin->math(ui->startAddressLineEdit->text()); });
    endAddress = 0;
    ut64 length = 0;
    emptyRange = true;
    if (ui->endAddressRadioButton->isChecked()) {
        endAddress = LOCK(session, { return rizin->math(ui->endAddressLineEdit->text()); });
        if (endAddress > startAddress) {
            length = endAddress - startAddress;
            ui->lengthLineEdit->setText(QString("0x%1").arg(length, 0, 16));
            this->endAddress = endAddress - 1;
            emptyRange = false;
        } else if (endAddress == startAddress) {
            ui->lengthLineEdit->setText("0");
            return allowEmpty;
        } else {
            ui->lengthLineEdit->setText("Invalid");
            return false;
        }
    } else {
        // we edited the length, so update the end address to be start address + length
        length = LOCK(session, { return rizin->math(ui->lengthLineEdit->text()); });
        if (length == 0) {
            ui->endAddressLineEdit->setText("Empty");
            return allowEmpty;
        } else if (UINT64_MAX - startAddress < length - 1) {
            ui->endAddressLineEdit->setText("Invalid");
            return false;
        } else {
            endAddress = startAddress + length - 1;
            emptyRange = false;
            if (endAddress == UINT64_MAX) {
                ui->endAddressLineEdit->setText(QString("2^64"));
            } else {
                ui->endAddressLineEdit->setText(QString("0x%1").arg(endAddress + 1, 0, 16));
            }
        }
    }

    // Warn the user for potentially heavy operation
    if (length > 0x25000) {
        warningVisibile = true;
    }

    ui->selectionWarningLabel->setVisible(warningVisibile);
    return true;
}

void HexdumpRangeDialog::textEdited()
{
    const bool valid = validate();
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(valid);
}

void HexdumpRangeDialog::onRadioButtonClicked(bool checked)
{
    if (sender() == ui->endAddressRadioButton && checked == true) {
        ui->lengthLineEdit->setEnabled(false);
        ui->endAddressLineEdit->setEnabled(true);
        ui->endAddressLineEdit->setFocus();
    } else if (sender() == ui->lengthRadioButton && checked == true) {
        ui->lengthLineEdit->setEnabled(true);
        ui->endAddressLineEdit->setEnabled(false);
        ui->lengthLineEdit->setFocus();
    }
}
