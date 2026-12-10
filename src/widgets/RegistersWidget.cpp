#include "RegistersWidget.h"

#include "core/MainWindow.h"
#include "dialogs/RegisterProfileDialog.h"
#include "ui_RegistersWidget.h"

#include <QCollator>
#include <QLabel>
#include <QLineEdit>

RegistersWidget::RegistersWidget(Session *session, MainWindow *main)
    : CutterDockWidget(session, main),
      ui(new Ui::RegistersWidget),
      addressContextMenu(session, this, main),
      refreshDeferrer(createRefreshDeferrer([this]() { updateContents(); }))
{
    ui->setupUi(this);

    // setup register layout
    registerLayout->setVerticalSpacing(0);
    registerLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    ui->verticalLayout->addLayout(registerLayout);

    session->connect(&Session::refreshAll, this, &RegistersWidget::updateContents);
    session->connect(&RizinWrapper::registersChanged, this, &RegistersWidget::updateContents);
    connect(ui->configureProfileBtn, &QPushButton::clicked, this,
            &RegistersWidget::configureRegProfileClicked);

    // Hide shortcuts because there is no way of selecting an item and triger them
    for (auto &action : addressContextMenu.actions()) {
        action->setShortcut(QKeySequence());
        // setShortcutVisibleInContextMenu(false) doesn't work
    }
}

RegistersWidget::~RegistersWidget() = default;

void RegistersWidget::updateContents()
{
    if (!refreshDeferrer->attemptRefresh(nullptr)) {
        return;
    }
    setRegisterGrid();
}

void RegistersWidget::setRegisterGrid()
{
    int i = 0;
    int col = 0;
    QString regValue;
    QLabel *registerLabel;
    QLineEdit *registerEditValue;
    const auto registerRefs = LOCK(session, { return rizin->getRegisterRefValues(); });

    registerLen = registerRefs.size();
    for (auto &reg : registerRefs) {
        regValue = reg.value;
        // check if we already filled this grid space with label/value
        if (!registerLayout->itemAtPosition(i, col)) {
            registerLabel = new QLabel;
            registerLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
            registerLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            registerLabel->setMaximumWidth(60);
            registerLabel->setStyleSheet("font-weight: bold; font-family: mono;");
            registerEditValue = new QLineEdit;
            registerEditValue->setMaximumWidth(140);
            registerEditValue->setFont(Config()->getFont());
            registerLabel->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(registerLabel, &QWidget::customContextMenuRequested, this,
                    [this, registerEditValue, registerLabel](QPoint p) {
                        openContextMenu(registerLabel->mapToGlobal(p), registerEditValue->text());
                    });
            registerEditValue->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(registerEditValue, &QWidget::customContextMenuRequested, this,
                    [this, registerEditValue](QPoint p) {
                        openContextMenu(registerEditValue->mapToGlobal(p),
                                        registerEditValue->text());
                    });
            // add label and register value to grid
            registerLayout->addWidget(registerLabel, i, col);
            registerLayout->addWidget(registerEditValue, i, col + 1);
            connect(registerEditValue, &QLineEdit::editingFinished, [=]() {
                const QString regNameString = registerLabel->text();
                const QString regValueString = registerEditValue->text();
                LOCK(session, { rizin->setRegister(regNameString, regValueString); });
            });
        } else {
            QWidget *regNameWidget = registerLayout->itemAtPosition(i, col)->widget();
            QWidget *regValueWidget = registerLayout->itemAtPosition(i, col + 1)->widget();
            registerLabel = qobject_cast<QLabel *>(regNameWidget);
            registerEditValue = qobject_cast<QLineEdit *>(regValueWidget);
        }
        // decide to highlight QLine Box in case of change of register value
        if (regValue != registerEditValue->text() && !registerEditValue->text().isEmpty()) {
            registerEditValue->setStyleSheet("border: 1px solid green;");
        } else {
            // reset stylesheet
            registerEditValue->setStyleSheet("");
        }
        // define register label and value
        registerLabel->setText(reg.name);

        registerLabel->setToolTip(reg.ref);
        registerEditValue->setToolTip(reg.ref);

        registerEditValue->setPlaceholderText(regValue);
        registerEditValue->setText(regValue);
        i++;
        // decide if we should change column
        if (i >= (registerLen + numCols - 1) / numCols) {
            i = 0;
            col += 2;
        }
    }
}

void RegistersWidget::openContextMenu(QPoint point, const QString &address)
{
    addressContextMenu.setTarget(address.toULongLong(nullptr, 16));
    addressContextMenu.exec(point);
}

void RegistersWidget::configureRegProfileClicked()
{
    RegisterProfileDialog dialog(session, this);
    dialog.setProfileData(LOCK(session, { return rizin->getRegisterProfile(); }));
    dialog.setProfilePath(currProfilePath);
    dialog.fillProfilePaths(Config()->getRecentRegProfiles());

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    LOCK(session, { rizin->setRegisterProfile(dialog.getProfileData()); });
    currProfilePath = dialog.getProfilePath();

    if (dialog.getLoadedProfile() != RegisterProfile::Default) {
        Config()->addRecentRegProfile(dialog.getSerializedProfilePath());
    }
}
