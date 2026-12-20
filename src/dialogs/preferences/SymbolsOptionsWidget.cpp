#include "SymbolsOptionsWidget.h"

#include "PreferencesDialog.h"
#include "core/MainWindow.h"
#include "core/sessions/Session.h"
#include "ui_SymbolsOptionsWidget.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QPushButton>
#include <QUrl>

SymbolsOptionsWidget::SymbolsOptionsWidget(Session *session, PreferencesDialog *parent)
    : QDialog(parent),
      mainWindow(parent->getMainWindow()),
      ui(new Ui::SymbolsOptionsWidget),
      session(session)
{
    ui->setupUi(this);

    updateSymbolsOptions();

    auto symbolOptionsChanged = [this, session] {
        session->disconnect(&Session::symbolsOptionsChanged, this,
                            &SymbolsOptionsWidget::updateSymbolsOptions);
        session->triggerSymbolsOptionsChanged();
        session->connect(&Session::symbolsOptionsChanged, this,
                         &SymbolsOptionsWidget::updateSymbolsOptions);
    };

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    connect(ui->debuginfodCheckBox, &QCheckBox::checkStateChanged, this,
            [this, session, symbolOptionsChanged](bool checked) {
                updateDebuginfodLayout();
                LOCK(session, { rizin->setConfig("bin.dbginfo.debuginfod", checked); });
                symbolOptionsChanged();
            });
#else
    connect(ui->debuginfodCheckBox, &QCheckBox::stateChanged, this,
            [this, session, symbolOptionsChanged](bool checked) {
                updateDebuginfodLayout();
                LOCK(session, { rizin->setConfig("bin.dbginfo.debuginfod", checked); });
                symbolOptionsChanged();
            });
#endif
    connect(ui->pdbSelect, &QPushButton::clicked, this,
            &SymbolsOptionsWidget::pdbSelectButtonClicked);
    connect(ui->reanalyzeButton, &QPushButton::clicked, this, &SymbolsOptionsWidget::reanalyze);

    connect(ui->debuginfodLineEdit, &QLineEdit::editingFinished, this,
            [this, session, symbolOptionsChanged] {
                LOCK(session, {
                    rizin->setConfig("bin.dbginfo.debuginfod_urls", ui->debuginfodLineEdit->text());
                });
                symbolOptionsChanged();
            });
    connect(ui->pdbServerEdit, &QLineEdit::editingFinished, this,
            [this, session, symbolOptionsChanged] {
                LOCK(session, { rizin->setConfig("pdb.server", ui->pdbServerEdit->text()); });
                symbolOptionsChanged();
            });
    session->connect(&Session::symbolsOptionsChanged, this,
                     &SymbolsOptionsWidget::updateSymbolsOptions);
}

SymbolsOptionsWidget::~SymbolsOptionsWidget() {}

void SymbolsOptionsWidget::updateSymbolsOptions()
{
    // pdbServer
    ui->pdbServerEdit->setText(LOCK(session, { return rizin->getConfig("pdb.server"); }));
    // debuginfod
    ui->debuginfodCheckBox->setChecked(
            LOCK(session, { return rizin->getConfigb("bin.dbginfo.debuginfod"); }));
    ui->debuginfodLineEdit->setText(
            LOCK(session, { return rizin->getConfig("bin.dbginfo.debuginfod_urls"); }));
    updateDebuginfodLayout();
}

void SymbolsOptionsWidget::pdbSelectButtonClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Select PDB file"), QString(),
                                                          tr("PDB file (*.pdb);;All files (*)"));

    if (!fileName.isEmpty()) {
        ui->pdbLineEdit->setText(QDir::toNativeSeparators(fileName));
    }
}

void SymbolsOptionsWidget::updateDebuginfodLayout()
{
    ui->debuginfodLineEdit->setEnabled(ui->debuginfodCheckBox->isChecked());
}

void SymbolsOptionsWidget::reanalyze()
{
    mainWindow->onActionAnalyzeTriggered();
    const QUrl pdbFile = QUrl::fromUserInput(ui->pdbLineEdit->text());
    if (pdbFile.isValid() && pdbFile.isLocalFile()) {
        const QFileInfo pdbFileInfo(pdbFile.toLocalFile());
        if (pdbFileInfo.exists() && pdbFileInfo.isFile()) {
            LOCK(session, { rizin->loadPDB(ui->pdbLineEdit->text()); });
            mainWindow->refreshAll();
            session->message(tr("%1 loaded.").arg(ui->pdbLineEdit->text()));
        }
    }
}
