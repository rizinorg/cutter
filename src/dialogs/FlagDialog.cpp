#include "FlagDialog.h"

#include "core/sessions/Session.h"
#include "ui_FlagDialog.h"

#include <QIntValidator>

#include <utility>

FlagDialog::FlagDialog(Session *session, RVA offset, QWidget *parent, QString flagNameHint)
    : QDialog(parent),
      ui(new Ui::FlagDialog),
      offset(offset),
      flagName(std::move(flagNameHint)),
      flagOffset(RVA_INVALID),
      session(session)
{
    // Setup UI
    ui->setupUi(this);
    setWindowFlags(windowFlags() & (~Qt::WindowContextHelpButtonHint));
    {
        auto rizin = session->lock();
        RzCore *core = rizin.core();
        const RzFlagItem *flag = flagName.isEmpty()
                ? rz_flag_get_i(core->flags, offset)
                : rz_flag_get(core->flags, flagName.toUtf8().constData());
        if (!flagName.isEmpty()) {
            flagOffset = offset;
        } else if (flag) {
            flagName = QString(flag->name);
            flagOffset = flag->offset;
        }
        if (flag && flag->size > 0) {
            flagSize = flag->size;
        }
    }

    auto sizeValidator = new QIntValidator(ui->sizeEdit);
    sizeValidator->setBottom(1);
    ui->sizeEdit->setValidator(sizeValidator);
    ui->sizeEdit->setText(QString::number(flagSize));
    if (!flagName.isEmpty()) {
        ui->nameEdit->setText(flagName);
        ui->labelAction->setText(tr("Edit flag at %1").arg(rzAddressString(offset)));
    } else {
        ui->labelAction->setText(tr("Add flag at %1").arg(rzAddressString(offset)));
    }

    // Connect slots
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &FlagDialog::buttonBoxAccepted);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &FlagDialog::buttonBoxRejected);
}

FlagDialog::~FlagDialog() {}

void FlagDialog::buttonBoxAccepted()
{
    const RVA size = ui->sizeEdit->text().toULongLong();
    const QString name = ui->nameEdit->text();

    if (name.isEmpty()) {
        if (flagOffset != RVA_INVALID) {
            // Empty name and flag exists -> delete the flag
            LOCK(session, { rizin->delFlag(flagName); });
        } else {
            // Flag was not existing and we gave an empty name, do nothing
        }
    } else {
        if (flagOffset != RVA_INVALID) {
            // Name provided and flag exists -> rename it and apply the new size
            if (name != flagName) {
                LOCK(session, { rizin->renameFlag(flagName, name); });
            }
            if (size != flagSize) {
                LOCK(session, { rizin->addFlag(flagOffset, name, size); });
            }
        } else {
            // Name provided and flag does not exist -> create the flag
            LOCK(session, { rizin->addFlag(offset, name, size); });
        }
    }
    close();
    this->setResult(QDialog::Accepted);
}

void FlagDialog::buttonBoxRejected()
{
    close();
    this->setResult(QDialog::Rejected);
}
