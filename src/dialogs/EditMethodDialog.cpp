#include "EditMethodDialog.h"

#include "RizinCpp.h"
#include "core/sessions/Session.h"
#include "ui_EditMethodDialog.h"

#include <QComboBox>

EditMethodDialog::EditMethodDialog(Session *session, bool classFixed, QWidget *parent)
    : QDialog(parent), ui(new Ui::EditMethodDialog), session(session)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & (~Qt::WindowContextHelpButtonHint));

    if (classFixed) {
        classLabel = new QLabel(this);
        ui->formLayout->setItem(0, QFormLayout::FieldRole, new QWidgetItem(classLabel));
    } else {
        classComboBox = new QComboBox(this);
        ui->formLayout->setItem(0, QFormLayout::FieldRole, new QWidgetItem(classComboBox));
        for (auto &cls : LOCK(session, { return rizin->getAllAnalysisClasses(true); })) {
            classComboBox->addItem(cls, cls);
        }
    }

    updateVirtualUI();
    validateInput();

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    connect(ui->virtualCheckBox, &QCheckBox::checkStateChanged, this,
            &EditMethodDialog::updateVirtualUI);
    connect(ui->autoRenameCheckBox, &QCheckBox::checkStateChanged, this,
            &EditMethodDialog::updateAutoRenameEnabled);
#else
    connect(ui->virtualCheckBox, &QCheckBox::stateChanged, this,
            &EditMethodDialog::updateVirtualUI);
    connect(ui->autoRenameCheckBox, &QCheckBox::stateChanged, this,
            &EditMethodDialog::updateAutoRenameEnabled);
#endif
    connect(ui->nameEdit, &QLineEdit::textChanged, this, &EditMethodDialog::validateInput);
    connect(ui->realNameEdit, &QLineEdit::textChanged, this, &EditMethodDialog::updateName);

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this,
            &EditMethodDialog::onButtonBoxAccepted);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this,
            &EditMethodDialog::onButtonBoxRejected);
}

EditMethodDialog::~EditMethodDialog() {}

void EditMethodDialog::onButtonBoxAccepted() {}

void EditMethodDialog::onButtonBoxRejected()
{
    close();
}

void EditMethodDialog::updateVirtualUI()
{
    const bool enabled = ui->virtualCheckBox->isChecked();
    ui->vtableOffsetEdit->setEnabled(enabled);
    ui->vtableOffsetLabel->setEnabled(enabled);
}

void EditMethodDialog::validateInput()
{
    for (auto button : ui->buttonBox->buttons()) {
        if (ui->buttonBox->buttonRole(button) == QDialogButtonBox::AcceptRole) {
            button->setEnabled(inputValid());
            return;
        }
    }
}

void EditMethodDialog::updateName()
{
    if (ui->autoRenameCheckBox->isChecked()) {
        ui->nameEdit->setText(convertRealNameToName(ui->realNameEdit->text()));
    }

    validateInput();
}

void EditMethodDialog::updateAutoRenameEnabled()
{
    ui->nameEdit->setEnabled(!ui->autoRenameCheckBox->isChecked());

    if (ui->autoRenameCheckBox->isChecked()) {
        ui->nameEdit->setText(convertRealNameToName(ui->realNameEdit->text()));
    }
}

bool EditMethodDialog::inputValid()
{
    if (ui->nameEdit->text().isEmpty() || ui->realNameEdit->text().isEmpty()) {
        return false;
    }
    // TODO: do more checks here, for example for name clashes
    return true;
}

QString EditMethodDialog::convertRealNameToName(const QString &realName)
{
    return fromOwnedCharPtr(rz_str_sanitize_sdb_key(realName.toUtf8().constData()));
}

void EditMethodDialog::setClass(const QString &className)
{
    if (classComboBox) {
        if (className.isEmpty()) {
            classComboBox->setCurrentIndex(0);
            return;
        }

        for (int i = 0; i < classComboBox->count(); i++) {
            const QString cls = classComboBox->itemData(i).toString();
            if (cls == className) {
                classComboBox->setCurrentIndex(i);
                break;
            }
        }
    } else {
        classLabel->setText(className);
        fixedClass = className;
    }

    validateInput();
}

void EditMethodDialog::setMethod(const AnalysisMethodDescription &desc)
{
    ui->nameEdit->setText(desc.name);
    ui->realNameEdit->setText(desc.realName);
    ui->addressEdit->setText(desc.addr != RVA_INVALID ? rzAddressString(desc.addr) : nullptr);

    if (desc.vtableOffset >= 0) {
        ui->virtualCheckBox->setChecked(true);
        ui->vtableOffsetEdit->setText(QString::number(desc.vtableOffset));
    } else {
        ui->virtualCheckBox->setChecked(false);
        ui->vtableOffsetEdit->setText(nullptr);
    }

    // Check if auto-rename should be enabled
    const bool enableAutoRename = ui->nameEdit->text().isEmpty()
            || ui->nameEdit->text() == convertRealNameToName(ui->realNameEdit->text());
    ui->autoRenameCheckBox->setChecked(enableAutoRename);

    // Set focus to real name edit widget if auto-rename is enabled
    if (enableAutoRename) {
        ui->realNameEdit->setFocus();
    }

    updateVirtualUI();
    validateInput();
}

QString EditMethodDialog::getClass() const
{
    if (classComboBox) {
        const int index = classComboBox->currentIndex();
        if (index < 0) {
            return nullptr;
        }
        return classComboBox->itemData(index).toString();
    } else {
        return fixedClass;
    }
}

AnalysisMethodDescription EditMethodDialog::getMethod() const
{
    AnalysisMethodDescription ret;
    ret.name = ui->nameEdit->text();
    ret.realName = ui->realNameEdit->text();
    ret.addr = LOCK(session, { return rizin->num(ui->addressEdit->text()); });
    if (!ui->virtualCheckBox->isChecked()) {
        ret.vtableOffset = -1;
    } else {
        ret.vtableOffset = LOCK(session, { return rizin->num(ui->vtableOffsetEdit->text()); });
    }
    return ret;
}

bool EditMethodDialog::showDialog(Session *session, const QString &title, bool classFixed,
                                  QString *className, AnalysisMethodDescription *desc,
                                  QWidget *parent)
{
    EditMethodDialog dialog(session, classFixed, parent);
    dialog.setWindowTitle(title);
    dialog.setClass(*className);
    dialog.setMethod(*desc);
    const int result = dialog.exec();
    *className = dialog.getClass();
    *desc = dialog.getMethod();
    return result == QDialog::DialogCode::Accepted;
}

void EditMethodDialog::newMethod(Session *session, QString className, const QString &meth,
                                 QWidget *parent)
{
    AnalysisMethodDescription desc;
    desc.name = convertRealNameToName(meth);
    desc.realName = meth;
    desc.vtableOffset = -1;
    desc.addr = LOCK(session, { return rizin->getOffset(); });

    if (!showDialog(session, tr("Create Method"), false, &className, &desc, parent)) {
        return;
    }

    LOCK(session, { rizin->setAnalysisMethod(className, desc); });
}

void EditMethodDialog::editMethod(Session *session, const QString &className, const QString &meth,
                                  QWidget *parent)
{
    AnalysisMethodDescription desc;
    if (!LOCK(session, { return rizin->getAnalysisMethod(className, meth, &desc); })) {
        return;
    }

    QString chosenClass = className;
    if (!showDialog(session, tr("Edit Method"), false, &chosenClass, &desc, parent)) {
        return;
    }
    if (chosenClass != className) {
        // class combo box is editable, moving the method means leaving the old class
        LOCK(session, { rizin->deleteAnalysisMethod(className, meth); });
        LOCK(session, { rizin->setAnalysisMethod(chosenClass, desc); });
        return;
    }
    if (desc.name != meth) {
        LOCK(session, { rizin->renameAnalysisMethod(className, meth, desc.name); });
    }
    LOCK(session, { rizin->setAnalysisMethod(className, desc); });
}
