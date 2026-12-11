#include "AsmOptionsWidget.h"

#include "PreferencesDialog.h"
#include "common/Configuration.h"
#include "common/Helpers.h"
#include "ui_AsmOptionsWidget.h"

#include <QFontDialog>
#include <QLabel>

AsmOptionsWidget::AsmOptionsWidget(Session *session, PreferencesDialog *dialog)
    : QDialog(dialog), ui(new Ui::AsmOptionsWidget), session(session)
{

    ui->setupUi(this);

    ui->syntaxComboBox->blockSignals(true);
    for (const auto &syntax : LOCK(session, { return rizin->getConfigOptions("asm.syntax"); })) {
        ui->syntaxComboBox->addItem(syntax, syntax);
    }
    ui->syntaxComboBox->blockSignals(false);

    checkboxes = { { ui->describeCheckBox, "asm.describe" },
                   { ui->refptrCheckBox, "asm.refptr" },
                   { ui->xrefCheckBox, "asm.xrefs" },
                   { ui->bblineCheckBox, "asm.bb.line" },
                   { ui->varsubCheckBox, "asm.sub.var" },
                   { ui->varsubOnlyCheckBox, "asm.sub.varonly" },
                   { ui->lbytesCheckBox, "asm.lbytes" },
                   { ui->bytespaceCheckBox, "asm.bytes.space" },
                   { ui->bytesCheckBox, "asm.bytes" },
                   { ui->xrefCheckBox, "asm.xrefs" },
                   { ui->indentCheckBox, "asm.indent" },
                   { ui->offsetCheckBox, "asm.offset" },
                   { ui->relOffsetCheckBox, "asm.reloff" },
                   { ui->relOffFlagsCheckBox, "asm.reloff.flags" },
                   { ui->slowCheckBox, "asm.slow" },
                   { ui->linesCheckBox, "asm.lines" },
                   { ui->fcnlinesCheckBox, "asm.lines.fcn" },
                   { ui->flgoffCheckBox, "asm.flags.offset" },
                   { ui->emuCheckBox, "asm.emu" },
                   { ui->emuStrCheckBox, "emu.str" },
                   { ui->varsumCheckBox, "asm.var.summary" },
                   { ui->sizeCheckBox, "asm.size" },
                   { ui->realnameCheckBox, "asm.flags.real" } };

    QList<ConfigCheckbox>::iterator confCheckbox;

    // Connect each checkbox from "checkboxes" to the generic signal "checkboxEnabler"
    for (confCheckbox = checkboxes.begin(); confCheckbox != checkboxes.end(); ++confCheckbox) {
        const QString val = confCheckbox->config;
        QCheckBox &cb = *confCheckbox->checkBox;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        connect(confCheckbox->checkBox, &QCheckBox::checkStateChanged,
                [this, val, &cb]() { checkboxEnabler(&cb, val); });
#else
        connect(confCheckbox->checkBox, &QCheckBox::stateChanged,
                [this, val, &cb]() { checkboxEnabler(&cb, val); });
#endif
    }

    using indexSignalType = void (QComboBox::*)(int);
    connect(ui->commentsComboBox, static_cast<indexSignalType>(&QComboBox::currentIndexChanged),
            this, &AsmOptionsWidget::commentsComboBoxChanged);
    connect(ui->asmComboBox, static_cast<indexSignalType>(&QComboBox::currentIndexChanged), this,
            &AsmOptionsWidget::asmComboBoxChanged);
    connect(ui->offsetCheckBox, &QCheckBox::toggled, this,
            &AsmOptionsWidget::offsetCheckBoxToggled);
    connect(ui->relOffsetCheckBox, &QCheckBox::toggled, this,
            &AsmOptionsWidget::relOffCheckBoxToggled);
    session->connect(&Session::asmOptionsChanged, this,
                     &AsmOptionsWidget::updateAsmOptionsFromVars);

    connect(ui->varTooltipsCheckBox, &QCheckBox::toggled, [this](bool checked) {
        Config()->setShowVarTooltips(checked);
        triggerAsmOptionsChanged();
    });

    connect(ui->syntaxComboBox, static_cast<indexSignalType>(&QComboBox::currentIndexChanged), this,
            &AsmOptionsWidget::onSyntaxComboBoxCurrentIndexChanged);
    connect(ui->caseComboBox, static_cast<indexSignalType>(&QComboBox::currentIndexChanged), this,
            &AsmOptionsWidget::onCaseComboBoxCurrentIndexChanged);

    connect(ui->cmtcolSpinBox, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this,
            &AsmOptionsWidget::onCmtcolSpinBoxValueChanged);
    connect(ui->nbytesSpinBox, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this,
            &AsmOptionsWidget::onNbytesSpinBoxValueChanged);
    connect(ui->asmTabsSpinBox, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this,
            &AsmOptionsWidget::onAsmTabsSpinBoxValueChanged);
    connect(ui->asmTabsOffSpinBox, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this, &AsmOptionsWidget::onAsmTabsOffSpinBoxValueChanged);

    connect(ui->bytesCheckBox, &QCheckBox::toggled, this,
            &AsmOptionsWidget::onBytesCheckBoxToggled);
    connect(ui->varsubCheckBox, &QCheckBox::toggled, this,
            &AsmOptionsWidget::onVarsubCheckBoxToggled);
    connect(ui->previewCheckBox, &QCheckBox::toggled, this,
            &AsmOptionsWidget::onPreviewCheckBoxToggled);

    connect(ui->buttonBox, &QDialogButtonBox::clicked, this, &AsmOptionsWidget::onButtonBoxClicked);

    updateAsmOptionsFromVars();
}

AsmOptionsWidget::~AsmOptionsWidget() {}

void AsmOptionsWidget::updateAsmOptionsFromVars()
{
    const bool cmtRightEnabled = LOCK(session, { return rizin->getConfigb("asm.cmt.right"); });
    ui->cmtcolSpinBox->blockSignals(true);
    ui->cmtcolSpinBox->setValue(LOCK(session, { return rizin->getConfigi("asm.cmt.col"); }));
    ui->cmtcolSpinBox->blockSignals(false);
    ui->cmtcolSpinBox->setEnabled(cmtRightEnabled);

    const bool offsetsEnabled = LOCK(session, { return rizin->getConfigb("asm.offset"); });
    ui->relOffsetLabel->setEnabled(offsetsEnabled);
    ui->relOffsetCheckBox->setEnabled(offsetsEnabled);
    ui->relOffFlagsCheckBox->setEnabled(
            LOCK(session, { return rizin->getConfigb("asm.offset"); })
            && LOCK(session, { return rizin->getConfigb("asm.reloff"); }));

    const bool bytesEnabled = LOCK(session, { return rizin->getConfigb("asm.bytes"); });
    ui->bytespaceCheckBox->setEnabled(bytesEnabled);
    ui->lbytesCheckBox->setEnabled(bytesEnabled);
    ui->nbytesSpinBox->blockSignals(true);
    ui->nbytesSpinBox->setValue(LOCK(session, { return rizin->getConfigi("asm.nbytes"); }));
    ui->nbytesSpinBox->blockSignals(false);
    ui->nbytesLabel->setEnabled(bytesEnabled);
    ui->nbytesSpinBox->setEnabled(bytesEnabled);
    const bool varsubEnabled = LOCK(session, { return rizin->getConfigb("asm.sub.var"); });
    ui->varsubOnlyCheckBox->setEnabled(varsubEnabled);

    ui->asmComboBox->blockSignals(true);
    if (LOCK(session, { return rizin->getConfigb("asm.esil"); })) {
        ui->asmComboBox->setCurrentIndex(1);
    } else if (LOCK(session, { return rizin->getConfigb("asm.pseudo"); })) {
        ui->asmComboBox->setCurrentIndex(2);
    } else {
        ui->asmComboBox->setCurrentIndex(0);
    }
    ui->asmComboBox->blockSignals(false);

    const QString currentSyntax = LOCK(session, { return rizin->getConfig("asm.syntax"); });
    for (int i = 0; i < ui->syntaxComboBox->count(); i++) {
        if (ui->syntaxComboBox->itemData(i) == currentSyntax) {
            ui->syntaxComboBox->blockSignals(true);
            ui->syntaxComboBox->setCurrentIndex(i);
            ui->syntaxComboBox->blockSignals(false);
            break;
        }
    }

    ui->caseComboBox->blockSignals(true);
    if (LOCK(session, { return rizin->getConfigb("asm.ucase"); })) {
        ui->caseComboBox->setCurrentIndex(1);
    } else if (LOCK(session, { return rizin->getConfigb("asm.capitalize"); })) {
        ui->caseComboBox->setCurrentIndex(2);
    } else {
        ui->caseComboBox->setCurrentIndex(0);
    }
    ui->caseComboBox->blockSignals(false);

    ui->asmTabsSpinBox->blockSignals(true);
    ui->asmTabsSpinBox->setValue(LOCK(session, { return rizin->getConfigi("asm.tabs"); }));
    ui->asmTabsSpinBox->blockSignals(false);

    ui->asmTabsOffSpinBox->blockSignals(true);
    ui->asmTabsOffSpinBox->setValue(LOCK(session, { return rizin->getConfigi("asm.tabs.off"); }));
    ui->asmTabsOffSpinBox->blockSignals(false);

    ui->previewCheckBox->blockSignals(true);
    ui->previewCheckBox->setChecked(Config()->getPreviewValue());
    ui->previewCheckBox->blockSignals(false);

    qhelpers::setCheckedWithoutSignals(ui->varTooltipsCheckBox, Config()->getShowVarTooltips());

    QList<ConfigCheckbox>::iterator confCheckbox;

    // Set the value for each checkbox in "checkboxes" as it exists in the configuration
    auto rizin = session->lock();
    for (confCheckbox = checkboxes.begin(); confCheckbox != checkboxes.end(); ++confCheckbox) {
        qhelpers::setCheckedWithoutSignals(confCheckbox->checkBox,
                                           rizin->getConfigb(confCheckbox->config));
    }
}

void AsmOptionsWidget::resetToDefault()
{
    Config()->resetToDefaultAsmOptions();
    updateAsmOptionsFromVars();
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::triggerAsmOptionsChanged() const
{
    session->disconnect(&Session::asmOptionsChanged, this,
                        &AsmOptionsWidget::updateAsmOptionsFromVars);
    session->triggerAsmOptionsChanged();
    session->connect(&Session::asmOptionsChanged, this,
                     &AsmOptionsWidget::updateAsmOptionsFromVars);
}

void AsmOptionsWidget::onCmtcolSpinBoxValueChanged(int value)
{
    Config()->setConfig("asm.cmt.col", value);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onBytesCheckBoxToggled(bool checked)
{
    Config()->setConfig("asm.bytes", checked);
    ui->bytespaceCheckBox->setEnabled(checked);
    ui->lbytesCheckBox->setEnabled(checked);
    ui->nbytesLabel->setEnabled(checked);
    ui->nbytesSpinBox->setEnabled(checked);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onNbytesSpinBoxValueChanged(int value)
{
    Config()->setConfig("asm.nbytes", value);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onSyntaxComboBoxCurrentIndexChanged(int index)
{
    Config()->setConfig("asm.syntax",
                        ui->syntaxComboBox->itemData(index).toString().toUtf8().constData());
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onCaseComboBoxCurrentIndexChanged(int index)
{
    bool ucase;
    bool capitalize;

    switch (index) {
    // lowercase
    case 0:
    default:
        ucase = false;
        capitalize = false;
        break;

    // uppercase
    case 1:
        ucase = true;
        capitalize = false;
        break;

    case 2:
        ucase = false;
        capitalize = true;
        break;
    }

    Config()->setConfig("asm.ucase", ucase);
    Config()->setConfig("asm.capitalize", capitalize);

    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onAsmTabsSpinBoxValueChanged(int value)
{
    Config()->setConfig("asm.tabs", value);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onAsmTabsOffSpinBoxValueChanged(int value)
{
    Config()->setConfig("asm.tabs.off", value);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onVarsubCheckBoxToggled(bool checked)
{
    Config()->setConfig("asm.sub.var", checked);
    ui->varsubOnlyCheckBox->setEnabled(checked);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onPreviewCheckBoxToggled(bool checked)
{
    Config()->setPreviewValue(checked);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::onButtonBoxClicked(QAbstractButton *button)
{
    switch (ui->buttonBox->buttonRole(button)) {
    case QDialogButtonBox::ButtonRole::ResetRole:
        resetToDefault();
        break;
    default:
        break;
    }
}

void AsmOptionsWidget::commentsComboBoxChanged(int index)
{
    // Check if comments should be set to right
    Config()->setConfig("asm.cmt.right", index != 1);
    // Check if comments are disabled
    ui->cmtcolSpinBox->setEnabled(index != 1);

    // Show\Hide comments in disassembly based on whether "Off" is selected
    Config()->setConfig("asm.comments", index != 2);
    // Enable comments-related checkboxes only if Comments are enabled
    ui->xrefCheckBox->setEnabled(index != 2);
    ui->refptrCheckBox->setEnabled(index != 2);
    ui->describeCheckBox->setEnabled(index != 2);

    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::asmComboBoxChanged(int index)
{
    // Check if ESIL enabled
    Config()->setConfig("asm.esil", index == 1);

    // Check if Pseudocode enabled
    Config()->setConfig("asm.pseudo", index == 2);
    triggerAsmOptionsChanged();
}

void AsmOptionsWidget::offsetCheckBoxToggled(bool checked)
{
    ui->relOffsetLabel->setEnabled(checked);
    ui->relOffsetCheckBox->setEnabled(checked);
    ui->relOffFlagsCheckBox->setEnabled(
            checked && LOCK(session, { return rizin->getConfigb("asm.reloff"); }));
}

void AsmOptionsWidget::relOffCheckBoxToggled(bool checked)
{
    ui->relOffFlagsCheckBox->setEnabled(
            checked && LOCK(session, { return rizin->getConfigb("asm.offset"); }));
}

void AsmOptionsWidget::checkboxEnabler(QCheckBox *checkBox, const QString &config)
{
    Config()->setConfig(config, checkBox->isChecked());
    triggerAsmOptionsChanged();
}
