#include "InterfaceOptionsWidget.h"

#include "Configuration.h"
#include "PreferencesDialog.h"
#include "common/Helpers.h"
#include "ui_InterfaceOptionsWidget.h"

#include <QComboBox>
#include <QSignalBlocker>

InterfaceOptionsWidget::InterfaceOptionsWidget(PreferencesDialog *dialog)
    : QDialog(dialog), ui(new Ui::InterfaceOptionsWidget)
{
    ui->setupUi(this);

    setUpComments();
    setUpConsole();
    setUpFunctions();
    setUpNavigationBar();
    setUpOmnibar();
    setUpQuickFilter();
    setUpStrings();
}

InterfaceOptionsWidget::~InterfaceOptionsWidget() {}

void InterfaceOptionsWidget::setUpComments()
{
    ui->commentsLayoutComboBox->addItem(tr("Horizontal"), "horizontal");
    ui->commentsLayoutComboBox->addItem(tr("Vertical"), "vertical");
    qhelpers::selectIndexByData(ui->commentsLayoutComboBox, Config()->getCommentsWidgetLayout(),
                                ui->commentsLayoutComboBox->findData("horizontal"));
    connect(ui->commentsLayoutComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                Config()->setCommentsWidgetLayout(
                        ui->commentsLayoutComboBox->itemData(index).toString());
            });
    connect(Config(), &Configuration::commentsWidgetLayoutChanged, this,
            [this](const QString &layout) {
                const QSignalBlocker blocker(ui->commentsLayoutComboBox);
                qhelpers::selectIndexByData(ui->commentsLayoutComboBox, layout,
                                            ui->commentsLayoutComboBox->findData("horizontal"));
            });
}

void InterfaceOptionsWidget::setUpConsole()
{
    ui->consoleWrapCheckBox->setChecked(Config()->getConsoleWrapEnabled());
    connect(ui->consoleWrapCheckBox, &QCheckBox::toggled, Config(),
            &Configuration::setConsoleWrapEnabled);
    connect(Config(), &Configuration::consoleWrapChanged, this, [this](bool enabled) {
        qhelpers::setCheckedWithoutSignals(ui->consoleWrapCheckBox, enabled);
    });
}

void InterfaceOptionsWidget::setUpNavigationBar()
{
    ui->navbarLegendCheckBox->setChecked(Config()->getNavBarLegendEnabled());
    connect(ui->navbarLegendCheckBox, &QCheckBox::toggled, Config(),
            &Configuration::setNavBarLegendEnabled);
    connect(Config(), &Configuration::navBarLegendChanged, this, [this](bool enabled) {
        qhelpers::setCheckedWithoutSignals(ui->navbarLegendCheckBox, enabled);
    });
}

void InterfaceOptionsWidget::setUpStrings()
{
    ui->showRawStringsCheckBox->setChecked(Config()->getShowRawStrings());
    connect(ui->showRawStringsCheckBox, &QCheckBox::toggled, Config(),
            &Configuration::setShowRawStrings);
    connect(Config(), &Configuration::showRawStringsChanged, this, [this](bool enabled) {
        qhelpers::setCheckedWithoutSignals(ui->showRawStringsCheckBox, enabled);
    });
}

void InterfaceOptionsWidget::setUpFunctions()
{
    ui->functionsLayoutComboBox->addItem(tr("Horizontal"), "horizontal");
    ui->functionsLayoutComboBox->addItem(tr("Vertical"), "vertical");
    qhelpers::selectIndexByData(ui->functionsLayoutComboBox, Config()->getFunctionsWidgetLayout(),
                                ui->functionsLayoutComboBox->findData("horizontal"));
    connect(ui->functionsLayoutComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                Config()->setFunctionsWidgetLayout(
                        ui->functionsLayoutComboBox->itemData(index).toString());
            });
    connect(Config(), &Configuration::functionsWidgetLayoutChanged, this,
            [this](const QString &layout) {
                const QSignalBlocker blocker(ui->functionsLayoutComboBox);
                qhelpers::selectIndexByData(ui->functionsLayoutComboBox, layout,
                                            ui->functionsLayoutComboBox->findData("horizontal"));
            });

    const bool truncate = Config()->getTruncateFunctionNameCol();
    ui->fcnTruncateCheckBox->setChecked(truncate);
    ui->fcnTruncateSpinBox->setEnabled(truncate);
    ui->fcnTruncateSpinBox->setValue(Config()->getFunctionNameColWidth());

    connect(ui->fcnTruncateCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        ui->fcnTruncateSpinBox->setEnabled(checked);
        Config()->setTruncateFunctionNameCol(checked);
    });

    connect<void (QSpinBox::*)(int)>(ui->fcnTruncateSpinBox, &QSpinBox::valueChanged, Config(),
                                     &Configuration::setFunctionNameColWidth);
}

void InterfaceOptionsWidget::setUpOmnibar()
{
    const bool limitEntries = Config()->getOmnibarLimitEntries();
    ui->omnibarCountCheckBox->setChecked(limitEntries);
    ui->omnibarCountSpinBox->setValue(Config()->getOmnibarEntriesCount());

    auto toggleWidgets = [this](bool enable) {
        ui->omnibarCountSpinBox->setEnabled(enable);
        ui->omnibarIncrementLabel->setEnabled(enable);
        ui->omnibarIncrementSpinBox->setEnabled(enable);
    };
    toggleWidgets(limitEntries);
    ui->omnibarIncrementSpinBox->setValue(Config()->getOmnibarEntriesIncrement());

    connect(ui->omnibarCountCheckBox, &QCheckBox::toggled, this, [toggleWidgets](bool checked) {
        Config()->setOmnibarLimitEntries(checked);
        toggleWidgets(checked);
    });
    connect<void (QSpinBox::*)(int)>(ui->omnibarCountSpinBox, &QSpinBox::valueChanged, Config(),
                                     &Configuration::setOmnibarEntriesCount);
    connect<void (QSpinBox::*)(int)>(ui->omnibarIncrementSpinBox, &QSpinBox::valueChanged, Config(),
                                     &Configuration::setOmnibarEntriesIncrement);
}

void InterfaceOptionsWidget::setUpQuickFilter()
{
    ui->quickFilterCheckBox->setChecked(Config()->getShowQuickFilter());
    connect(ui->quickFilterCheckBox, &QCheckBox::toggled, Config(),
            &Configuration::setShowQuickFilter);

    ui->itemCountCheckBox->setChecked(Config()->getItemCountVisible());
    connect(ui->itemCountCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        Config()->setItemCountVisible(checked);
        ui->hideItemCountCheckBox->setEnabled(checked);
    });

    connect(ui->hideItemCountCheckBox, &QCheckBox::toggled, Config(),
            &Configuration::setItemCountAutoHide);
    ui->hideItemCountCheckBox->setChecked(Config()->getItemCountAutoHide());
    ui->hideItemCountCheckBox->setEnabled(ui->itemCountCheckBox->isChecked());
}
