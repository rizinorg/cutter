#include "core/MainWindow.h"

#include "ui_MainWindow.h"

// Common Headers
#include "CutterApplication.h"
#include "CutterConfig.h"
#include "RizinWrapper.h"
#include "common/AnalysisTask.h"
#include "common/BugReporting.h"
#include "common/ColorThemeWorker.h"
#include "common/Helpers.h"
#include "common/PythonManager.h"
#include "common/RunScriptTask.h"
#include "common/SvgIconEngine.h"
#include "common/TempConfig.h"
#include "plugins/CutterPlugin.h"
#include "plugins/PluginManager.h"
#include "shortcuts/ShortcutManager.h"
#include "widgets/ProgressIndicator.h"

// Dialogs
#include "dialogs/AboutDialog.h"
#include "dialogs/AsyncTaskDialog.h"
#include "dialogs/CommentsDialog.h"
#include "dialogs/InitialOptionsDialog.h"
#include "dialogs/LayoutManager.h"
#include "dialogs/MapFileDialog.h"
#include "dialogs/NewFileDialog.h"
#include "dialogs/SubBinarySelectorDialog.h"
#include "dialogs/WelcomeDialog.h"
#include "dialogs/preferences/PreferencesDialog.h"

// Widgets Headers
#include "widgets/BacktraceWidget.h"
#include "widgets/BreakpointWidget.h"
#include "widgets/CallGraph.h"
#include "widgets/ClassesWidget.h"
#include "widgets/CommentsWidget.h"
#include "widgets/ConsoleWidget.h"
#include "widgets/Dashboard.h"
#include "widgets/DebugActions.h"
#include "widgets/DecompilerWidget.h"
#include "widgets/DisassemblerGraphView.h"
#include "widgets/DisassemblyWidget.h"
#include "widgets/EntrypointWidget.h"
#include "widgets/ExportsWidget.h"
#include "widgets/FlagsWidget.h"
#include "widgets/FlirtWidget.h"
#include "widgets/FunctionsWidget.h"
#include "widgets/GlobalsWidget.h"
#include "widgets/GraphWidget.h"
#include "widgets/HeadersWidget.h"
#include "widgets/HeapDockWidget.h"
#include "widgets/HexdumpWidget.h"
#include "widgets/ImportsWidget.h"
#include "widgets/MemoryMapWidget.h"
#include "widgets/Omnibar.h"
#include "widgets/OverviewWidget.h"
#include "widgets/ProcessesWidget.h"
#include "widgets/RegisterRefsWidget.h"
#include "widgets/RegistersWidget.h"
#include "widgets/RelocsWidget.h"
#include "widgets/ResourcesWidget.h"
#include "widgets/RizinGraphWidget.h"
#include "widgets/SdbWidget.h"
#include "widgets/SearchWidget.h"
#include "widgets/SectionsWidget.h"
#include "widgets/SegmentsWidget.h"
#include "widgets/StackWidget.h"
#include "widgets/StringsWidget.h"
#include "widgets/SymbolsWidget.h"
#include "widgets/ThreadsWidget.h"
#include "widgets/TypesWidget.h"
#include "widgets/VTablesWidget.h"
#include "widgets/VisualNavbar.h"

// Qt Headers
#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMessageBox>
#include <QProcess>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QStringListModel>
#include <QStyleFactory>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QSysInfo>
#include <QTextCursor>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidgetItem>
#include <QtGlobal>

// Graphics
#include <QGraphicsEllipseItem>
#include <QGraphicsScene>
#include <QGraphicsView>
// Tools
#include "tools/basefind/BaseFindDialog.h"

template<class T>
T *getNewInstance(Session *session, MainWindow *m)
{
    return new T(session, m);
}

using namespace Cutter;

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      session(new Session { static_cast<CutterApplication *>(qApp)->rizinPluginsEnabled() }),
      tabsOnTop(false),
      ui(new Ui::MainWindow),
      ioModesController(session, this),
      configuration(Config())
{
    Session::setInstance(session);
    ThemeWorker().setSession(session);
}

MainWindow::~MainWindow()
{
    // the docks use the session until they are destroyed, so destroy them first
    qDeleteAll(findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly));
    delete takeCentralWidget();
    delete session;
}

void MainWindow::initUI()
{
    ui->setupUi(this);

    // Initialize context menu extensions for plugins
    disassemblyContextMenuExtensions = new QMenu(tr("Plugins"), this);
    addressableContextMenuExtensions = new QMenu(tr("Plugins"), this);

    connect(ui->actionExtraDecompiler, &QAction::triggered, this, &MainWindow::addExtraDecompiler);
    connect(ui->actionExtraGraph, &QAction::triggered, this, &MainWindow::addExtraGraph);
    connect(ui->actionExtraDisassembly, &QAction::triggered, this,
            &MainWindow::addExtraDisassembly);
    connect(ui->actionExtraHexdump, &QAction::triggered, this, &MainWindow::addExtraHexdump);
    connect(ui->actionCommitChanges, &QAction::triggered, this,
            [this]() { LOCK(session, { rizin->commitWriteCache(); }); });
    ui->actionCommitChanges->setEnabled(false);
    session->connect(&RizinWrapper::ioCacheChanged, ui->actionCommitChanges,
                       &QAction::setEnabled);

    widgetTypeToConstructorMap.insert(GraphWidget::getWidgetType(), getNewInstance<GraphWidget>);
    widgetTypeToConstructorMap.insert(DisassemblyWidget::getWidgetType(),
                                      getNewInstance<DisassemblyWidget>);
    widgetTypeToConstructorMap.insert(HexdumpWidget::getWidgetType(),
                                      getNewInstance<HexdumpWidget>);
    widgetTypeToConstructorMap.insert(DecompilerWidget::getWidgetType(),
                                      getNewInstance<DecompilerWidget>);

    initToolBar();
    initDocks();

    emptyState = saveState();
    /*
     *  Some global shortcuts
     */

    // Period goes to command entry
    const QShortcut *cmdShortcut = Shortcuts()->makeQShortcut("Console.focusConsole", this);
    connect(cmdShortcut, &QShortcut::activated, consoleDock, &ConsoleWidget::focusInputLineEdit);

    // S goes to goto entry
    const QShortcut *seekShortcut = Shortcuts()->makeQShortcut("General.seek", this);
    connect(seekShortcut, &QShortcut::activated, this->omnibar,
            [this]() { this->omnibar->setFocus(); });
    const QShortcut *seekToFuncEndShortcut =
            Shortcuts()->makeQShortcut("General.seekToFunctionEnd", this);
    connect(seekToFuncEndShortcut, &QShortcut::activated, this,
            &MainWindow::seekToFunctionLastInstruction);
    const QShortcut *seekToFuncStartShortcut =
            Shortcuts()->makeQShortcut("General.seekToFunctionStart", this);
    connect(seekToFuncStartShortcut, &QShortcut::activated, this, &MainWindow::seekToFunctionStart);

    Shortcuts()->setupAction(*ui->actionRefreshContents, "General.refreshContents");

    connect(ui->actionZoomIn, &QAction::triggered, this, &MainWindow::onZoomIn);
    connect(ui->actionZoomOut, &QAction::triggered, this, &MainWindow::onZoomOut);
    connect(ui->actionZoomReset, &QAction::triggered, this, &MainWindow::onZoomReset);

    session->connect(&DebugController::toggleDebugView, this, &MainWindow::toggleDebugView);

    session->connect(&Session::showMemoryWidgetRequested, this,
                     static_cast<void (MainWindow::*)()>(&MainWindow::showMemoryWidget));
    session->connect(&Session::showAddressRequested, this, &MainWindow::showAddress);

    session->connect(&Session::showTypeRequested, typesDock, [this](const QString &typeName) {
        typesDock->toggleDockWidget(true);
        typesDock->selectTypeByName(typeName);
    });

    updateTasksIndicator();
    connect(session->getAsyncTaskManager(), &AsyncTaskManager::tasksChanged, this,
            &MainWindow::updateTasksIndicator);

    // Undo and redo seek
    Shortcuts()->setupAction(*ui->actionBackward, "General.back");
    Shortcuts()->setupAction(*ui->actionForward, "General.forward");

    initBackForwardMenu();

    session->connect(&RizinWrapper::ioModeChanged, this, &MainWindow::setAvailableIOModeOptions);

    auto *ioModeActionGroup = new QActionGroup(this);

    ioModeActionGroup->addAction(ui->actionCacheMode);
    ioModeActionGroup->addAction(ui->actionWriteMode);
    ioModeActionGroup->addAction(ui->actionReadOnly);

    connect(ui->actionCacheMode, &QAction::triggered, this, [this]() {
        ioModesController.setIOMode(IOModesController::Mode::CACHE);
        setAvailableIOModeOptions();
    });

    connect(ui->actionWriteMode, &QAction::triggered, this, [this]() {
        ioModesController.setIOMode(IOModesController::Mode::WRITE);
        setAvailableIOModeOptions();
    });

    connect(ui->actionReadOnly, &QAction::triggered, this, [this]() {
        ioModesController.setIOMode(IOModesController::Mode::READ_ONLY);
        setAvailableIOModeOptions();
    });

    connect(ui->actionSaveLayout, &QAction::triggered, this, &MainWindow::saveNamedLayout);
    connect(ui->actionManageLayouts, &QAction::triggered, this, &MainWindow::manageLayouts);
    connect(ui->actionDocumentation, &QAction::triggered, this, &MainWindow::documentationClicked);

    /* Setup plugins interfaces */
    const auto &plugins = Plugins()->getPlugins();
    for (auto &plugin : plugins) {
        plugin->setupInterface(this);
    }

    // Check if plugins are loaded and display tooltips accordingly
    ui->menuWindows->setToolTipsVisible(true);
    if (plugins.empty()) {
        ui->menuPlugins->menuAction()->setToolTip(
                tr("No plugins are installed. Check the plugins section on Cutter documentation to "
                   "learn more."));
        ui->menuPlugins->setEnabled(false);
    } else if (ui->menuPlugins->isEmpty()) {
        ui->menuPlugins->menuAction()->setToolTip(
                tr("The installed plugins didn't add entries to this menu."));
        ui->menuPlugins->setEnabled(false);
    }

    connect(ui->actionUnlock, &QAction::toggled, this, [this](bool unlock) { lockDocks(!unlock); });

#if QT_VERSION < QT_VERSION_CHECK(5, 7, 0)
    ui->actionGrouped_dock_dragging->setVisible(false);
#endif

    enableDebugWidgetsMenu(false);
    readSettings();

    // Display tooltip for the Analyze Program action
    ui->actionAnalyze->setToolTip(tr("Analyze the program using Rizin's \"aaa\" command"));
    ui->menuFile->setToolTipsVisible(true);
}

void MainWindow::initToolBar()
{
    chooseThemeIcons();

    // Sepparator between undo/redo and goto lineEdit
    auto *spacer3 = new QWidget();
    spacer3->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    spacer3->setStyleSheet("background-color: rgba(0,0,0,0)");
    spacer3->setMinimumSize(20, 20);
    spacer3->setMaximumWidth(100);
    ui->mainToolBar->addWidget(spacer3);

    const auto *debugActions = new DebugActions(session, ui->mainToolBar, this);
    // Debug menu
    auto debugViewAction = ui->menuDebug->addAction(tr("View"));
    debugViewAction->setMenu(ui->menuAddDebugWidgets);
    ui->menuDebug->addSeparator();
    ui->menuDebug->addAction(debugActions->actionStart);
    ui->menuDebug->addAction(debugActions->actionStartEmul);
    ui->menuDebug->addAction(debugActions->actionAttach);
    ui->menuDebug->addAction(debugActions->actionStartRemote);
    ui->menuDebug->addAction(debugActions->actionStop);
    ui->menuDebug->addSeparator();
    ui->menuDebug->addAction(debugActions->actionStep);
    ui->menuDebug->addAction(debugActions->actionStepOver);
    ui->menuDebug->addAction(debugActions->actionStepOut);
    ui->menuDebug->addAction(debugActions->actionStepBack);
    ui->menuDebug->addSeparator();
    ui->menuDebug->addAction(debugActions->actionContinue);
    ui->menuDebug->addAction(debugActions->actionContinueUntilCall);
    ui->menuDebug->addAction(debugActions->actionContinueUntilSyscall);
    ui->menuDebug->addAction(debugActions->actionContinueBack);
    ui->menuDebug->addSeparator();
    ui->menuDebug->addAction(debugActions->actionTrace);

    // Sepparator between undo/redo and goto lineEdit
    auto *spacer4 = new QWidget();
    spacer4->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    spacer4->setStyleSheet("background-color: rgba(0,0,0,0)");
    spacer4->setMinimumSize(10, 10);
    spacer4->setMaximumWidth(10);
    ui->mainToolBar->addWidget(spacer4);

    // Omnibar LineEdit
    this->omnibar = new Omnibar(session, this);
    ui->mainToolBar->addWidget(this->omnibar);

    // Add special separators to the toolbar that expand to separate groups of elements
    auto *spacer2 = new QWidget();
    spacer2->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    spacer2->setStyleSheet("background-color: rgba(0,0,0,0)");
    spacer2->setMinimumSize(10, 10);
    spacer2->setMaximumWidth(300);
    ui->mainToolBar->addWidget(spacer2);

    // Separator between back/forward and undo/redo buttons
    auto *spacer = new QWidget();
    spacer->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    spacer->setStyleSheet("background-color: rgba(0,0,0,0)");
    spacer->setMinimumSize(20, 20);
    ui->mainToolBar->addWidget(spacer);

    tasksProgressIndicator = new ProgressIndicator();
    tasksProgressIndicator->setStyleSheet("background-color: rgba(0,0,0,0)");
    ui->mainToolBar->addWidget(tasksProgressIndicator);

    auto *spacerEnd = new QWidget();
    spacerEnd->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    spacerEnd->setStyleSheet("background-color: rgba(0,0,0,0)");
    spacerEnd->setMinimumSize(4, 0);
    spacerEnd->setMaximumWidth(4);
    ui->mainToolBar->addWidget(spacerEnd);

    // Visual navigation tool bar
    this->visualNavbar = new VisualNavbar(session, this);
    this->visualNavbar->setMovable(false);
    addToolBarBreak(Qt::TopToolBarArea);
    addToolBar(visualNavbar);
    QObject::connect(configuration, &Configuration::colorsUpdated, this,
                     [this]() { this->visualNavbar->updateGraphicsScene(); });
    QObject::connect(configuration, &Configuration::interfaceThemeChanged, this,
                     &MainWindow::chooseThemeIcons);

    connect(ui->actionNew, &QAction::triggered, this, &MainWindow::onActionNewTriggered);
    connect(ui->actionSave, &QAction::triggered, this, &MainWindow::onActionSaveTriggered);
    connect(ui->actionSaveAs, &QAction::triggered, this, &MainWindow::onActionSaveAsTriggered);
    connect(ui->actionQuit, &QAction::triggered, this, &MainWindow::onActionQuitTriggered);

    connect(ui->actionBaseFind, &QAction::triggered, this, &MainWindow::onActionBaseFindTriggered);
    connect(ui->actionBackward, &QAction::triggered, this, &MainWindow::onActionBackwardTriggered);
    connect(ui->actionForward, &QAction::triggered, this, &MainWindow::onActionForwardTriggered);
    connect(ui->actionRefreshContents, &QAction::triggered, this,
            &MainWindow::onActionRefreshContentsTriggered);
    connect(ui->actionPreferences, &QAction::triggered, this,
            &MainWindow::onActionPreferencesTriggered);

    connect(ui->actionRefreshPanels, &QAction::triggered, this,
            &MainWindow::onActionRefreshPanelsTriggered);
    connect(ui->actionDefaultLayout, &QAction::triggered, this,
            &MainWindow::onActionDefaultTriggered);
    connect(ui->actionTabsOnTop, &QAction::triggered, this,
            &MainWindow::onActionTabsOnTopTriggered);
    connect(ui->actionGroupedDockDragging, &QAction::toggled, this,
            &MainWindow::onActionGroupedDockDraggingTriggered);

    connect(ui->actionDisasAddComment, &QAction::triggered, this,
            &MainWindow::onActionDisasAddCommentTriggered);
    connect(ui->actionMap, &QAction::triggered, this, &MainWindow::onActionMapTriggered);
    connect(ui->actionImportPdb, &QAction::triggered, this,
            &MainWindow::onActionImportPdbTriggered);
    connect(ui->actionExportAsCode, &QAction::triggered, this,
            &MainWindow::onActionExportAsCodeTriggered);
    connect(ui->actionApplySigFromFile, &QAction::triggered, this,
            &MainWindow::onActionApplySigFromFileTriggered);
    connect(ui->actionCreateNewSig, &QAction::triggered, this,
            &MainWindow::onActionCreateNewSigTriggered);

    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::onActionAboutTriggered);
    connect(ui->actionIssue, &QAction::triggered, this, &MainWindow::onActionIssueTriggered);
    connect(ui->actionResetSettings, &QAction::triggered, this,
            &MainWindow::onActionResetSettingsTriggered);
    connect(ui->actionTheme, &QAction::triggered, this, &MainWindow::chooseThemeIcons);
}

void MainWindow::initDocks()
{
    dockWidgets.reserve(20);
    consoleDock = new ConsoleWidget(session, this);

    overviewDock = new OverviewWidget(session, this);
    overviewDock->hide();
    actionOverview = overviewDock->toggleViewAction();
    connect(overviewDock, &OverviewWidget::isAvailableChanged, this,
            [this](bool isAvailable) { actionOverview->setEnabled(isAvailable); });
    actionOverview->setEnabled(overviewDock->getIsAvailable());
    actionOverview->setChecked(overviewDock->getUserOpened());

    dashboardDock = new Dashboard(session, this);
    functionsDock = new FunctionsWidget(session, this);
    typesDock = new TypesWidget(session, this);
    searchDock = new SearchWidget(session, this);
    commentsDock = new CommentsWidget(session, this);
    stringsDock = new StringsWidget(session, this);

    const QList<CutterDockWidget *> debugDocks = { stackDock = new StackWidget(session, this),
                                                   threadsDock = new ThreadsWidget(session, this),
                                                   processesDock = new ProcessesWidget(session, this),
                                                   backtraceDock = new BacktraceWidget(session, this),
                                                   registersDock = new RegistersWidget(session, this),
                                                   memoryMapDock = new MemoryMapWidget(session, this),
                                                   breakpointDock = new BreakpointWidget(session, this),
                                                   registerRefsDock = new RegisterRefsWidget(session, this),
                                                   heapDock = new HeapDockWidget(session, this) };

    const QList<CutterDockWidget *> infoDocks = {
        classesDock = new ClassesWidget(session, this),
        entrypointDock = new EntrypointWidget(session, this),
        exportsDock = new ExportsWidget(session, this),
        flagsDock = new FlagsWidget(session, this),
        headersDock = new HeadersWidget(session, this),
        importsDock = new ImportsWidget(session, this),
        relocsDock = new RelocsWidget(session, this),
        resourcesDock = new ResourcesWidget(session, this),
        sdbDock = new SdbWidget(session, this),
        sectionsDock = new SectionsWidget(session, this),
        segmentsDock = new SegmentsWidget(session, this),
        symbolsDock = new SymbolsWidget(session, this),
        globalsDock = new GlobalsWidget(session, this),
        vTablesDock = new VTablesWidget(session, this),
        flirtDock = new FlirtWidget(session, this),
        rzGraphDock = new RizinGraphWidget(session, this),
        callGraphDock = new CallGraphWidget(session, this, false),
        globalCallGraphDock = new CallGraphWidget(session, this, true),
    };

    auto makeActionList = [this](const QList<CutterDockWidget *> &docks) {
        QList<QAction *> result;
        for (auto dock : docks) {
            if (dock != nullptr) {
                result.push_back(dock->toggleViewAction());
            } else {
                auto separator = new QAction(this);
                separator->setSeparator(true);
                result.push_back(separator);
            }
        }
        return result;
    };

    const QList<CutterDockWidget *> windowDocks = {
        dashboardDock, nullptr,     functionsDock, overviewDock, nullptr,
        searchDock,    stringsDock, typesDock,     nullptr,
    };
    ui->menuWindows->insertActions(ui->actionExtraDecompiler, makeActionList(windowDocks));
    const QList<CutterDockWidget *> windowDocks2 = {
        consoleDock,
        commentsDock,
        nullptr,
    };
    ui->menuWindows->addActions(makeActionList(windowDocks2));
    ui->menuAddInfoWidgets->addActions(makeActionList(infoDocks));
    ui->menuAddDebugWidgets->addActions(makeActionList(debugDocks));

    auto uniqueDocks = windowDocks + windowDocks2 + infoDocks + debugDocks;
    for (auto dock : uniqueDocks) {
        if (dock) { // ignore nullptr used as separators
            addWidget(dock);
        }
    }
}

void MainWindow::toggleOverview(bool visibility, GraphWidget *targetGraph)
{
    if (!overviewDock) {
        return;
    }
    if (visibility) {
        overviewDock->setTargetGraphWidget(targetGraph);
    }
}

void MainWindow::updateTasksIndicator()
{
    const bool running = session->getAsyncTaskManager()->getTasksRunning();
    tasksProgressIndicator->setProgressIndicatorVisible(running);
}

void MainWindow::addExtraGraph()
{
    auto *extraDock = new GraphWidget(session, this);
    addExtraWidget(extraDock);
}

void MainWindow::addExtraHexdump()
{
    auto *extraDock = new HexdumpWidget(session, this);
    addExtraWidget(extraDock);
}

void MainWindow::addExtraDisassembly()
{
    auto *extraDock = new DisassemblyWidget(session, this);
    addExtraWidget(extraDock);
}

void MainWindow::addExtraDecompiler()
{
    auto *extraDock = new DecompilerWidget(session, this);
    addExtraWidget(extraDock);
}

void MainWindow::addExtraWidget(CutterDockWidget *extraDock)
{
    extraDock->setTransient(true);
    dockOnMainArea(extraDock);
    addWidget(extraDock);
    extraDock->show();
    extraDock->raise();
}

QMenu *MainWindow::getMenuByType(MenuType type)
{
    switch (type) {
    case MenuType::File:
        return ui->menuFile;
    case MenuType::Edit:
        return ui->menuEdit;
    case MenuType::View:
        return ui->menuView;
    case MenuType::Windows:
        return ui->menuWindows;
    case MenuType::Debug:
        return ui->menuDebug;
    case MenuType::Help:
        return ui->menuHelp;
    case MenuType::Plugins:
        return ui->menuPlugins;
    default:
        return nullptr;
    }
}

void MainWindow::addPluginDockWidget(CutterDockWidget *dockWidget)
{
    addWidget(dockWidget);
    ui->menuPlugins->addAction(dockWidget->toggleViewAction());
    addDockWidget(Qt::DockWidgetArea::TopDockWidgetArea, dockWidget);
    pluginDocks.push_back(dockWidget);
}

void MainWindow::addMenuFileAction(QAction *action)
{
    ui->menuFile->addAction(action);
}

void MainWindow::openNewFile(InitialOptions &options, bool skipOptionsDialog)
{
    if (!askForSubBinary(options)) {
        displayNewFileDialog();
        return;
    }

    setFilename(options.filename);

    /* Prompt to load filename.rz script */
    if (options.script.isEmpty()) {
        const QString script = QString("%1.rz").arg(this->filename);
        if (rz_file_exists(script.toStdString().data())) {
            QMessageBox mb(this);
            mb.setWindowTitle(tr("Script loading"));
            mb.setText(tr("Do you want to load the '%1' script?").arg(script));
            mb.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
            if (mb.exec() == QMessageBox::Yes) {
                options.script = script;
            }
        }
    }

    /* Show analysis options dialog */
    displayInitialOptionsDialog(options, skipOptionsDialog);
}

bool MainWindow::askForSubBinary(InitialOptions &options)
{
    const QString filePrefix = QStringLiteral("file://");
    QString path = options.filename;
    if (path.startsWith(filePrefix)) {
        path.remove(0, filePrefix.size());
    }
    if (!QFileInfo(path).isFile() || !options.loadBinInfo || options.subBinIndex >= 0) {
        return true;
    }

    QList<SubBinaryDescription> subBins;
    {
        auto rizin = session->lock();
        subBins = rizin->getSubBinaries(path);
    }
    if (subBins.size() < 2) {
        return true;
    }
    // no parent, similar to NewFileDialog, main window is still hidden here
    SubBinarySelectorDialog selector(path, subBins, nullptr);
    if (selector.exec() != QDialog::Accepted) {
        return false;
    }
    if (selector.isEntireFileSelected()) {
        // raw bytes of the whole container, see `rizin -n`.
        // analysis of those is meaningless until the user sets the arch, so it's off by default
        options.loadBinInfo = false;
        options.analysisCmd = {};
    } else {
        options.subBinIndex = selector.getSelectedSubBinary().index;
    }
    return true;
}

void MainWindow::openNewFileFailed(const QString &message)
{
    displayNewFileDialog();
    QMessageBox mb(this);
    mb.setIcon(QMessageBox::Critical);
    mb.setStandardButtons(QMessageBox::Ok);
    mb.setWindowTitle(tr("Cannot open file!"));
    mb.setText(message);
    mb.exec();
}

void MainWindow::displayWelcomeDialog()
{
    WelcomeDialog w(session);
    w.exec();
}

void MainWindow::displayNewFileDialog()
{
    auto *n = new NewFileDialog(session, this);
    newFileDialog = n;
    n->setAttribute(Qt::WA_DeleteOnClose);
    n->show();
}

void MainWindow::closeNewFileDialog()
{
    if (newFileDialog) {
        newFileDialog->close();
    }
    newFileDialog = nullptr;
}

void MainWindow::displayInitialOptionsDialog(const InitialOptions &options, bool skipOptionsDialog)
{
    auto o = new InitialOptionsDialog(session, this);
    o->setAttribute(Qt::WA_DeleteOnClose);
    o->loadOptions(options);

    if (skipOptionsDialog) {
        if (!options.projectFile.isEmpty()) {
            if (!openProject(options.projectFile)) {
                displayNewFileDialog();
            };
        } else {
            o->setupAndStartAnalysis();
        }
    } else {
        o->show();
    }
}

bool MainWindow::openProject(const QString &file)
{
    RzProjectErr err;
    RzList *res = rz_list_new();
    {
        auto rizin = session->lock();
        RzCore *core = rizin.core();
        err = rz_project_load_file(core, file.toUtf8().constData(), true, res);
    }
    if (err != RZ_PROJECT_ERR_SUCCESS) {
        const char *s = rz_project_err_message(err);
        QString msg = tr("Failed to open project: %1").arg(QString::fromUtf8(s));
        RzListIter *it;
        CutterRzListForeach (res, it, const char, s) {
            msg += "\n" + QString::fromUtf8(s);
        }
        QMessageBox::critical(this, tr("Open Project"), msg);
        rz_list_free(res);
        return false;
    }

    Config()->addRecentProject(file);

    rz_list_free(res);
    setFilename(file.trimmed());
    finalizeOpen();
    return true;
}

void MainWindow::finalizeOpen()
{
    {
        auto rizin = session->lock();
        rizin->getRegs();
        rizin->updateSeek();
    }
    refreshAll();
    // Add fortune message
    {
        auto rizin = session->lock();
        char *fortune = rz_core_fortune_get_random(rizin.core());
        if (fortune) {
            session->message("\n" + QString(fortune));
            free(fortune);
        }
    }

    // hide all docks before showing window to avoid false positive for refreshDeferrer
    for (auto dockWidget : dockWidgets) {
        dockWidget->hide();
    }

    const QSettings settings;
    auto geometry = settings.value("geometry").toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
        show();
    } else {
        showMaximized();
    }

    Config()->adjustColorThemeDarkness();
    setViewLayout(getViewLayout(layoutDefault));

    // Set focus to disasm or graph widget
    // Graph with function in it has focus priority over DisasmWidget.
    // If there are no graph/disasm widgets focus on MainWindow

    setFocus();
    bool graphContainsFunc = false;
    for (auto dockWidget : dockWidgets) {
        auto graphWidget = qobject_cast<GraphWidget *>(dockWidget);
        if (graphWidget && dockWidget->isVisibleToUser()) {
            graphContainsFunc = !graphWidget->getGraphView()->getBlocks().empty();
            if (graphContainsFunc) {
                dockWidget->raiseMemoryWidget();
                break;
            }
        }
        auto disasmWidget = qobject_cast<DisassemblyWidget *>(dockWidget);
        if (disasmWidget && dockWidget->isVisibleToUser()) {
            disasmWidget->raiseMemoryWidget();
            // continue looping in case there is a graph widget
        }
        auto decompilerWidget = qobject_cast<DecompilerWidget *>(dockWidget);
        if (decompilerWidget && dockWidget->isVisibleToUser()) {
            decompilerWidget->raiseMemoryWidget();
            // continue looping in case there is a graph widget
        }
    }
}

RzProjectErr MainWindow::saveProject(bool *canceled)
{
    const QString file = LOCK(session, { return rizin->getConfig("prj.file"); });
    if (file.isEmpty()) {
        return saveProjectAs(canceled);
    }
    if (canceled) {
        *canceled = false;
    }
    const RzProjectErr err = LOCK(session, {
        return rz_project_save_file(rizin.core(), file.toUtf8().constData(), false);
    });

    if (err == RZ_PROJECT_ERR_SUCCESS) {
        Config()->addRecentProject(file);
    }
    return err;
}

RzProjectErr MainWindow::saveProjectAs(bool *canceled)
{
    QString projectFile = LOCK(session, { return rizin->getConfig("prj.file"); });

    if (projectFile.isEmpty()) {
        // preferred name is of fromat 'binary.exe.rzdb'
        projectFile = QString("%1.%2").arg(filename).arg("rzdb");
    }

    QFileDialog fileDialog(this);
    // Append 'rzdb' suffix if it does not exist
    fileDialog.setDefaultSuffix("rzdb");
    const QString file = fileDialog.getSaveFileName(this, tr("Save Project"), projectFile,
                                                    tr("Rizin Project (*.rzdb)"));
    if (file.isEmpty()) {
        if (canceled) {
            *canceled = true;
        }
        return RZ_PROJECT_ERR_SUCCESS;
    }
    if (canceled) {
        *canceled = false;
    }
    const RzProjectErr err = LOCK(session, {
        return rz_project_save_file(rizin.core(), file.toUtf8().constData(),
                                    rz_config_get_bool(rizin.core()->config, "prj.compress"));
    });
    if (err == RZ_PROJECT_ERR_SUCCESS) {
        Config()->addRecentProject(file);
    }
    return err;
}

void MainWindow::showProjectSaveError(RzProjectErr err)
{
    if (err == RZ_PROJECT_ERR_SUCCESS) {
        return;
    }
    const char *s = rz_project_err_message(err);
    QMessageBox::critical(this, tr("Save Project"),
                          tr("Failed to save project: %1").arg(QString::fromUtf8(s)));
}

void MainWindow::setFilename(const QString &fn)
{
    // Add file name to window title
    this->filename = fn;
    this->setWindowTitle(APPNAME " – " + fn);
}

void MainWindow::closeEvent(QCloseEvent *event)
{

    // Check if there are uncommitted changes
    if (!ioModesController.askCommitUnsavedChanges()) {
        // if false, Cancel was chosen
        event->ignore();
        return;
    }

    activateWindow();

    const QMessageBox::StandardButton ret = QMessageBox::question(
            this, APPNAME, tr("Do you really want to exit?\nSave your project before closing!"),
            (QMessageBox::StandardButtons)(QMessageBox::Save | QMessageBox::Discard
                                           | QMessageBox::Cancel));
    if (ret == QMessageBox::Cancel) {
        event->ignore();
        return;
    }

    if (ret == QMessageBox::Save) {
        bool canceled;
        const RzProjectErr saveErr = saveProject(&canceled);
        if (canceled) {
            event->ignore();
            return;
        } else if (saveErr != RZ_PROJECT_ERR_SUCCESS) {
            event->ignore();
            showProjectSaveError(saveErr);
            return;
        }
    }

    if (!session->debug()->isCurrentlyDebugging()) {
        saveSettings();
    } else {
        session->debug()->stopDebug();
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    QMainWindow::paintEvent(event);
    /*
     * Dirty hack
     * Just to adjust the width of Functions Widget to fixed size.
     * After everything is drawn, restore the max width limit.
     */
    if (functionsDock && functionDockWidthToRestore) {
        functionsDock->setMaximumWidth(functionDockWidthToRestore);
        functionDockWidthToRestore = 0;
    }
}

void MainWindow::readSettings()
{
    QSettings settings;

    responsive = settings.value("responsive").toBool();
    lockDocks(settings.value("panelLock").toBool());
    tabsOnTop = settings.value("tabsOnTop").toBool();
    setTabLocation();
    const bool dockGroupedDragging = settings.value("docksGroupedDragging", false).toBool();
    ui->actionGroupedDockDragging->setChecked(dockGroupedDragging);
    onActionGroupedDockDraggingTriggered(dockGroupedDragging);

    loadLayouts(settings);
}

void MainWindow::saveSettings()
{
    QSettings settings;

    settings.setValue("panelLock", !ui->actionUnlock->isChecked());
    settings.setValue("tabsOnTop", tabsOnTop);
    settings.setValue("docksGroupedDragging", ui->actionGroupedDockDragging->isChecked());
    settings.setValue("geometry", saveGeometry());

    layouts[session->debug()->isCurrentlyDebugging() ? layoutDebug : layoutDefault] =
            getViewLayout();
    saveLayouts(settings);
}

void MainWindow::setTabLocation()
{
    if (tabsOnTop) {
        this->setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
        ui->actionTabsOnTop->setChecked(true);
    } else {
        this->setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::South);
        ui->actionTabsOnTop->setChecked(false);
    }
}

void MainWindow::refreshAll()
{
    session->triggerRefreshAll();
}

void MainWindow::lockDocks(bool lock)
{
    if (ui->actionUnlock->isChecked() == lock) {
        ui->actionUnlock->setChecked(!lock);
    }
    if (lock) {
        for (QDockWidget *dockWidget : findChildren<QDockWidget *>()) {
            dockWidget->setFeatures(QDockWidget::NoDockWidgetFeatures);
        }
    } else {
        for (QDockWidget *dockWidget : findChildren<QDockWidget *>()) {
            dockWidget->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable
                                    | QDockWidget::DockWidgetFloatable);
        }
    }
}

void MainWindow::restoreDocks()
{
    // Initial structure
    // func | main area | debug
    //      |___________|
    //      | console   |
    addDockWidget(Qt::LeftDockWidgetArea, functionsDock);
    splitDockWidget(functionsDock, dashboardDock, Qt::Horizontal);
    splitDockWidget(dashboardDock, stackDock, Qt::Horizontal);
    splitDockWidget(dashboardDock, consoleDock, Qt::Vertical);

    // overview bellow func
    splitDockWidget(functionsDock, overviewDock, Qt::Vertical);

    // main area
    tabifyDockWidget(dashboardDock, entrypointDock);
    tabifyDockWidget(dashboardDock, flagsDock);
    tabifyDockWidget(dashboardDock, stringsDock);
    tabifyDockWidget(dashboardDock, relocsDock);
    tabifyDockWidget(dashboardDock, importsDock);
    tabifyDockWidget(dashboardDock, exportsDock);
    tabifyDockWidget(dashboardDock, typesDock);
    tabifyDockWidget(dashboardDock, searchDock);
    tabifyDockWidget(dashboardDock, headersDock);
    tabifyDockWidget(dashboardDock, flirtDock);
    tabifyDockWidget(dashboardDock, symbolsDock);
    tabifyDockWidget(dashboardDock, globalsDock);
    tabifyDockWidget(dashboardDock, classesDock);
    tabifyDockWidget(dashboardDock, resourcesDock);
    tabifyDockWidget(dashboardDock, vTablesDock);
    tabifyDockWidget(dashboardDock, sdbDock);
    tabifyDockWidget(dashboardDock, memoryMapDock);
    tabifyDockWidget(dashboardDock, breakpointDock);
    tabifyDockWidget(dashboardDock, registerRefsDock);
    tabifyDockWidget(dashboardDock, rzGraphDock);
    tabifyDockWidget(dashboardDock, callGraphDock);
    tabifyDockWidget(dashboardDock, globalCallGraphDock);
    for (const auto &it : dockWidgets) {
        // Check whether or not current widgets is graph, hexdump or disasm
        if (isExtraMemoryWidget(it)) {
            tabifyDockWidget(dashboardDock, it);
        }
    }

    // Console | Sections/segments/comments
    splitDockWidget(consoleDock, sectionsDock, Qt::Horizontal);
    tabifyDockWidget(sectionsDock, segmentsDock);
    tabifyDockWidget(sectionsDock, commentsDock);

    // Add Stack, Registers, Threads and Backtrace vertically stacked
    splitDockWidget(stackDock, registersDock, Qt::Vertical);
    tabifyDockWidget(stackDock, backtraceDock);
    tabifyDockWidget(backtraceDock, threadsDock);
    tabifyDockWidget(threadsDock, processesDock);
    tabifyDockWidget(processesDock, heapDock);

    for (auto dock : pluginDocks) {
        dockOnMainArea(dock);
    }
}

bool MainWindow::isDebugWidget(QDockWidget *dock) const
{
    return dock == stackDock || dock == registersDock || dock == backtraceDock
            || dock == threadsDock || dock == memoryMapDock || dock == breakpointDock
            || dock == processesDock || dock == registerRefsDock || dock == heapDock;
}

bool MainWindow::isExtraMemoryWidget(QDockWidget *dock) const
{
    return qobject_cast<GraphWidget *>(dock) || qobject_cast<HexdumpWidget *>(dock)
            || qobject_cast<DisassemblyWidget *>(dock) || qobject_cast<DecompilerWidget *>(dock);
}

MemoryWidgetType MainWindow::getMemoryWidgetTypeToRestore()
{
    if (lastSyncMemoryWidget) {
        return lastSyncMemoryWidget->getType();
    }
    return MemoryWidgetType::Disassembly;
}

QString MainWindow::getUniqueObjectName(const QString &widgetType) const
{
    QStringList docks;
    docks.reserve(dockWidgets.size());
    QString name;
    for (const auto &it : dockWidgets) {
        name = it->objectName();
        if (name.split(';').at(0) == widgetType) {
            docks.push_back(name);
        }
    }

    if (docks.isEmpty()) {
        return widgetType;
    }

    int id = 0;
    while (docks.contains(widgetType + ";" + QString::number(id))) {
        id++;
    }

    return widgetType + ";" + QString::number(id);
}

void MainWindow::showMemoryWidget()
{
    if (lastSyncMemoryWidget) {
        if (lastSyncMemoryWidget->tryRaiseMemoryWidget()) {
            return;
        }
    }
    showMemoryWidget(MemoryWidgetType::Disassembly);
}

void MainWindow::showMemoryWidget(MemoryWidgetType type)
{
    for (auto &dock : dockWidgets) {
        if (auto memoryWidget = qobject_cast<MemoryDockWidget *>(dock)) {
            if (memoryWidget->getType() == type && memoryWidget->getSeekable()->isSynchronized()) {
                memoryWidget->tryRaiseMemoryWidget();
                return;
            }
        }
    }
    auto memoryDockWidget = addNewMemoryWidget(type, LOCK(session, { return rizin->getOffset(); }));
    memoryDockWidget->raiseMemoryWidget();
}

MemoryDockWidget *MainWindow::getOrCreateMemoryWidget(MemoryWidgetType type, RVA address,
                                                      bool synchronized)
{
    if (address == RVA_INVALID) {
        address = LOCK(session, { return rizin->getOffset(); });
    }

    for (auto &dock : dockWidgets) {
        if (auto memoryWidget = qobject_cast<MemoryDockWidget *>(dock)) {
            if (memoryWidget->getType() == type
                && memoryWidget->getSeekable()->isSynchronized() == synchronized) {
                if (address != RVA_INVALID) {
                    memoryWidget->getSeekable()->seek(address);
                }
                return memoryWidget;
            }
        }
    }

    return addNewMemoryWidget(type, address, synchronized);
}

QMenu *MainWindow::createShowInMenu(QWidget *parent, RVA address, AddressTypeHint addressType)
{
    auto *menu = new QMenu(parent);
    // Memory dock widgets
    for (auto &dock : dockWidgets) {
        if (auto memoryWidget = qobject_cast<MemoryDockWidget *>(dock)) {
            if (memoryWidget->getType() == MemoryWidgetType::Graph
                || memoryWidget->getType() == MemoryWidgetType::Decompiler) {
                if (addressType == AddressTypeHint::Data) {
                    continue;
                }
            }
            auto *action = new QAction(memoryWidget->windowTitle(), menu);
            connect(action, &QAction::triggered, this, [memoryWidget, address]() {
                memoryWidget->getSeekable()->seek(address);
                memoryWidget->raiseMemoryWidget();
            });
            menu->addAction(action);
        }
    }
    menu->addSeparator();
    // Rest of the AddressableDockWidgets that weren't added already
    for (auto &dock : dockWidgets) {
        if (auto memoryWidget = qobject_cast<AddressableDockWidget *>(dock)) {
            if (qobject_cast<MemoryDockWidget *>(dock)) {
                continue;
            }
            auto *action = new QAction(memoryWidget->windowTitle(), menu);
            connect(action, &QAction::triggered, this, [memoryWidget, address]() {
                memoryWidget->getSeekable()->seek(address);
                memoryWidget->raiseMemoryWidget();
            });
            menu->addAction(action);
        }
    }
    menu->addSeparator();
    auto createAddNewWidgetAction = [this, menu, address](const QString &label,
                                                          MemoryWidgetType type) {
        auto *action = new QAction(label, menu);
        connect(action, &QAction::triggered, this,
                [this, address, type]() { addNewMemoryWidget(type, address, false); });
        menu->addAction(action);
    };
    createAddNewWidgetAction(tr("New disassembly"), MemoryWidgetType::Disassembly);
    if (addressType != AddressTypeHint::Data) {
        createAddNewWidgetAction(tr("New graph"), MemoryWidgetType::Graph);
    }
    createAddNewWidgetAction(tr("New hexdump"), MemoryWidgetType::Hexdump);
    createAddNewWidgetAction(tr("New Decompiler"), MemoryWidgetType::Decompiler);
    return menu;
}

void MainWindow::setCurrentMemoryWidget(MemoryDockWidget *memoryWidget)
{
    if (memoryWidget->getSeekable()->isSynchronized()) {
        lastSyncMemoryWidget = memoryWidget;
    }
    lastMemoryWidget = memoryWidget;
}

MemoryDockWidget *MainWindow::getLastMemoryWidget()
{
    return lastMemoryWidget;
}

void MainWindow::showAddress(RVA addr)
{
    if (lastMemoryWidget && lastMemoryWidget->getType() == MemoryWidgetType::Graph) {
        const AddressTypeHint addressType = LOCK(session, { return rizin->getAddressType(addr); });

        MemoryWidgetType targetType;
        if (addressType == AddressTypeHint::Data) {
            targetType = MemoryWidgetType::Hexdump;
        } else if (addressType == AddressTypeHint::Function) {
            targetType = MemoryWidgetType::Graph;
        } else {
            targetType = MemoryWidgetType::Disassembly;
        }

        auto memoryWidget = getOrCreateMemoryWidget(targetType, addr, true);
        memoryWidget->tryRaiseMemoryWidget();
        setCurrentMemoryWidget(memoryWidget);
    } else {
        session->showMemoryWidget();
    }
}

MemoryDockWidget *MainWindow::addNewMemoryWidget(MemoryWidgetType type, RVA address,
                                                 bool synchronized)
{
    MemoryDockWidget *memoryWidget = nullptr;
    switch (type) {
    case MemoryWidgetType::Graph:
        memoryWidget = new GraphWidget(session, this);
        break;
    case MemoryWidgetType::Hexdump:
        memoryWidget = new HexdumpWidget(session, this);
        break;
    case MemoryWidgetType::Disassembly:
        memoryWidget = new DisassemblyWidget(session, this);
        break;
    case MemoryWidgetType::Decompiler:
        memoryWidget = new DecompilerWidget(session, this);
        break;
    case MemoryWidgetType::CallGraph:
        memoryWidget = new CallGraphWidget(session, this, false);
        break;
    case MemoryWidgetType::GlobalCallGraph:
        memoryWidget = new CallGraphWidget(session, this, true);
        break;
    }
    auto seekable = memoryWidget->getSeekable();
    seekable->setSynchronization(synchronized);
    seekable->seek(address);
    addExtraWidget(memoryWidget);
    return memoryWidget;
}

void MainWindow::initBackForwardMenu()
{
    auto prepareButtonMenu = [this](QAction *action) -> QMenu * {
        auto *button = qobject_cast<QToolButton *>(ui->mainToolBar->widgetForAction(action));
        if (!button) {
            return nullptr;
        }
        auto *menu = new QMenu(button);
        button->setMenu(menu);
        button->setPopupMode(QToolButton::DelayedPopup);
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, button,
                [menu, button](const QPoint &pos) { menu->exec(button->mapToGlobal(pos)); });

        const QFontMetrics metrics(font());
        // Roughly 10-16 lines depending on padding size, no need to calculate more precisely
        menu->setMaximumHeight(metrics.lineSpacing() * 20);

        menu->setToolTipsVisible(true);
        return menu;
    };

    if (auto menu = prepareButtonMenu(ui->actionBackward)) {
        menu->setObjectName("historyMenu");
        connect(menu, &QMenu::aboutToShow, menu,
                [this, menu]() { updateHistoryMenu(menu, false); });
    }
    if (auto menu = prepareButtonMenu(ui->actionForward)) {
        menu->setObjectName("forwardHistoryMenu");
        connect(menu, &QMenu::aboutToShow, menu, [this, menu]() { updateHistoryMenu(menu, true); });
    }
}

void MainWindow::updateHistoryMenu(QMenu *menu, bool redo)
{
    // Not too long so that whole screen doesn't get covered,
    // not too short so that reasonable length c++ names can be seen most of the time
    const int maxNameLength = 64;

    RzListIter *it;
    RzCoreSeekItem *undo;
    auto rizin = session->lock();
    RzCore *core = rizin.core();
    const RzList *list = rz_core_seek_list(core);

    bool history = true;
    QList<QAction *> actions;
    CutterRzListForeach (list, it, RzCoreSeekItem, undo) {
        const RzFlagItem *f = rz_flag_get_at(core->flags, undo->offset, true);
        const char *fname = nullptr;
        if (f) {
            if (f->offset != undo->offset) {
                const qint64 diff = undo->offset - f->offset;
                fname = rz_str_newf("%s+%" PFMT64d, f->name, diff);
            } else {
                fname = strdup(f->name);
            }
        }
        QString name = fname;
        const RVA offset = undo->offset;
        const bool current = undo->is_current;
        if (current) {
            history = false;
        }
        if (history != redo || current) { // Include current in both directions
            const QString addressString = rzAddressString(offset);

            const QString toolTip =
                    QString("%1 %2").arg(addressString, name); // show non truncated name in tooltip

            name.truncate(maxNameLength); // TODO:#1904 use common name shortening function
            QString label = QString("%1 (%2)").arg(name, addressString);
            if (current) {
                label = tr("current position (%1)").arg(addressString);
            }
            auto *action = new QAction(label, menu);
            action->setToolTip(toolTip);
            actions.push_back(action);
            if (current) {
                QFont font;
                font.setBold(true);
                action->setFont(font);
            }
        }
    }
    if (!redo) {
        std::reverse(actions.begin(), actions.end());
    }
    menu->clear();
    menu->addActions(actions);
    int steps = 0;
    for (const QAction *item : menu->actions()) {
        if (redo) {
            connect(item, &QAction::triggered, item, [this, steps]() {
                auto rizin = session->lock();
                for (int i = 0; i < steps; i++) {
                    rizin->seekNext();
                }
            });
        } else {
            connect(item, &QAction::triggered, item, [this, steps]() {
                auto rizin = session->lock();
                for (int i = 0; i < steps; i++) {
                    rizin->seekPrev();
                }
            });
        }
        ++steps;
    }
}

void MainWindow::updateLayoutsMenu()
{
    ui->menuLayouts->clear();
    for (auto it = layouts.begin(), end = layouts.end(); it != end; ++it) {
        const QString &name = it.key();
        if (isBuiltinLayoutName(name)) {
            continue;
        }
        auto action = new QAction(it.key(), ui->menuLayouts);
        connect(action, &QAction::triggered, this,
                [this, name]() { setViewLayout(getViewLayout(name)); });
        ui->menuLayouts->addAction(action);
    }
}

void MainWindow::saveNamedLayout()
{
    bool ok = false;
    QString name;
    QStringList names = layouts.keys();
    names.removeAll(layoutDebug);
    names.removeAll(layoutDefault);
    while (name.isEmpty() || isBuiltinLayoutName(name)) {
        if (ok) {
            QMessageBox::warning(this, tr("Save layout error"),
                                 tr("'%1' is not a valid name.").arg(name));
        }
        name = QInputDialog::getItem(this, tr("Save layout"), tr("Enter name"), names, -1, true,
                                     &ok);
        if (!ok) {
            return;
        }
    }
    layouts[name] = getViewLayout();
    updateLayoutsMenu();
    saveSettings();
}

void MainWindow::manageLayouts()
{
    LayoutManager layoutManger(layouts, this);
    layoutManger.exec();
    updateLayoutsMenu();
}

void MainWindow::addWidget(CutterDockWidget *widget)
{
    dockWidgets.push_back(widget);
}

void MainWindow::addMemoryDockWidget(MemoryDockWidget *widget)
{
    connect(widget, &QDockWidget::visibilityChanged, this, [this, widget](bool visibility) {
        if (visibility) {
            setCurrentMemoryWidget(widget);
        }
    });
}

void MainWindow::removeWidget(CutterDockWidget *widget)
{
    dockWidgets.removeAll(widget);
    pluginDocks.removeAll(widget);
    if (lastSyncMemoryWidget == widget) {
        lastSyncMemoryWidget = nullptr;
    }
    if (lastMemoryWidget == widget) {
        lastMemoryWidget = nullptr;
    }
}

void MainWindow::showZenDocks()
{
    const QList<QDockWidget *> zenDocks = { functionsDock, dashboardDock, stringsDock, searchDock,
                                            importsDock };
    functionDockWidthToRestore = functionsDock->maximumWidth();
    functionsDock->setMaximumWidth(200);
    for (auto w : dockWidgets) {
        if (zenDocks.contains(w) || isExtraMemoryWidget(w)) {
            w->show();
        }
    }
    dashboardDock->raise();
}

void MainWindow::showDebugDocks()
{
    QList<QDockWidget *> debugDocks = {
        functionsDock, stringsDock, searchDock,    stackDock,      registersDock,
        backtraceDock, threadsDock, memoryMapDock, breakpointDock,
    };
    if (QSysInfo::kernelType() == "linux" || session->debug()->isCurrentlyRemoteDebugging()) {
        debugDocks.append(heapDock);
    }
    functionDockWidthToRestore = functionsDock->maximumWidth();
    functionsDock->setMaximumWidth(200);
    auto registerWidth = qhelpers::forceWidth(registersDock, std::min(500, this->width() / 4));
    auto registerHeight = qhelpers::forceHeight(registersDock, std::max(100, height() / 2));
    QDockWidget *widgetToFocus = nullptr;
    for (auto w : dockWidgets) {
        if (debugDocks.contains(w) || isExtraMemoryWidget(w)) {
            w->show();
        }
        if (qobject_cast<DisassemblyWidget *>(w)) {
            widgetToFocus = w;
        }
    }
    registerHeight.restoreHeight(registersDock);
    registerWidth.restoreWidth(registersDock);
    if (widgetToFocus) {
        widgetToFocus->raise();
    }
}

void MainWindow::dockOnMainArea(QDockWidget *widget)
{
    QDockWidget *best = nullptr;
    float bestScore = 1;
    // choose best existing area for placing the new widget
    for (auto dock : dockWidgets) {
        if (dock->isHidden() || dock == widget || dock->isFloating()
            || // tabifying onto floating dock using code doesn't work well
            dock->parentWidget() != this) { // floating group isn't considered floating
            continue;
        }
        float newScore = 0;
        if (isExtraMemoryWidget(dock)) {
            newScore += 10000000; // prefer existing disssasembly and graph widgets
        }
        newScore += dock->width() * dock->height(); // the bigger the better

        if (newScore > bestScore) {
            bestScore = newScore;
            best = dock;
        }
    }
    if (best) {
        tabifyDockWidget(best, widget);
    } else {
        addDockWidget(Qt::TopDockWidgetArea, widget, Qt::Orientation::Horizontal);
    }
}

void MainWindow::enableDebugWidgetsMenu(bool enable)
{
    for (QAction *action : ui->menuAddDebugWidgets->actions()) {
        // The breakpoints menu should be available outside of debug
        if (!action->text().contains("Breakpoints")) {
            action->setEnabled(enable);
        }
    }
}

CutterLayout MainWindow::getViewLayout()
{
    CutterLayout layout;
    layout.geometry = saveGeometry();
    layout.state = saveState();

    for (auto dock : dockWidgets) {
        QVariantMap properties;
        if (auto cutterDock = qobject_cast<CutterDockWidget *>(dock)) {
            properties = cutterDock->serializeViewProprties();
        }
        layout.viewProperties.insert(dock->objectName(), properties);
    }
    return layout;
}

CutterLayout MainWindow::getViewLayout(const QString &name)
{
    auto it = layouts.find(name);
    if (it != layouts.end()) {
        return *it;
    }
    return {};
}

void MainWindow::setViewLayout(const CutterLayout &layout)
{
    const bool isDefault = layout.state.isEmpty() || layout.geometry.isEmpty();
    const bool isDebug = session->debug()->isCurrentlyDebugging();

    // make a copy to avoid iterating over container from which items are being removed
    auto widgetsToClose = dockWidgets;

    for (auto dock : widgetsToClose) {
        dock->hide();
        dock->close();
        dock->setFloating(false); // tabifyDockWidget doesn't work if dock is floating
        removeDockWidget(dock);
    }

    QStringList docksToCreate;
    if (isDefault) {
        docksToCreate =
                QStringList { DisassemblyWidget::getWidgetType(), GraphWidget::getWidgetType(),
                              HexdumpWidget::getWidgetType(), DecompilerWidget::getWidgetType() };
    } else {
        docksToCreate = layout.viewProperties.keys();
    }

    for (const auto &it : docksToCreate) {
        if (std::none_of(dockWidgets.constBegin(), dockWidgets.constEnd(),
                         [&it](QDockWidget *w) { return w->objectName() == it; })) {
            auto className = it.split(';').at(0);
            if (widgetTypeToConstructorMap.contains(className)) {
                auto widget = widgetTypeToConstructorMap[className](session, this);
                widget->setObjectName(it);
                addExtraWidget(widget);
            }
        }
    }

    restoreDocks();

    QList<QDockWidget *> newDocks;

    for (auto dock : dockWidgets) {
        auto properties = layout.viewProperties.find(dock->objectName());
        if (properties != layout.viewProperties.end()) {
            dock->deserializeViewProperties(*properties);
        } else {
            dock->deserializeViewProperties({}); // call with empty properties to reset the widget
            newDocks.push_back(dock);
        }
        dock->ignoreVisibilityStatus(true);
    }

    if (!isDefault) {
        restoreState(layout.state);

        for (auto dock : newDocks) {
            dock->hide(); // hide to prevent dockOnMainArea putting them on each other
        }
        for (auto dock : newDocks) {
            dockOnMainArea(dock);
            // Show any new docks by default.
            // Showing new builtin docks helps discovering features added in latest release.
            // Installing a new plugin hints that usre will likely want to use it.
            dock->show();
        }
    } else {
        if (isDebug) {
            showDebugDocks();
        } else {
            showZenDocks();
        }
    }

    for (auto dock : dockWidgets) {
        dock->ignoreVisibilityStatus(false);
    }
    lastSyncMemoryWidget = nullptr;
    lastMemoryWidget = nullptr;
}

void MainWindow::loadLayouts(QSettings &settings)
{
    this->layouts.clear();
    const int size = settings.beginReadArray("layouts");
    for (int i = 0; i < size; i++) {
        CutterLayout layout;
        settings.setArrayIndex(i);
        const QString name = settings.value("name", "layout").toString();
        layout.geometry = settings.value("geometry").toByteArray();
        layout.state = settings.value("state").toByteArray();

        auto docks = settings.value("docks").toMap();
        for (auto it = docks.begin(), end = docks.end(); it != end; it++) {
            layout.viewProperties.insert(it.key(), it.value().toMap());
        }

        layouts.insert(name, layout);
    }
    settings.endArray();
    updateLayoutsMenu();
}

void MainWindow::saveLayouts(QSettings &settings)
{
    settings.beginWriteArray("layouts", layouts.size());
    int arrayIndex = 0;
    for (auto it = layouts.begin(), end = layouts.end(); it != end; ++it, ++arrayIndex) {
        settings.setArrayIndex(arrayIndex);
        settings.setValue("name", it.key());
        auto &layout = it.value();
        settings.setValue("state", layout.state);
        settings.setValue("geometry", layout.geometry);
        QVariantMap properties;
        for (auto it = layout.viewProperties.begin(), end = layout.viewProperties.end(); it != end;
             ++it) {
            properties.insert(it.key(), it.value());
        }
        settings.setValue("docks", properties);
    }
    settings.endArray();
}

void MainWindow::onActionDefaultTriggered()
{
    if (session->debug()->isCurrentlyDebugging()) {
        layouts[layoutDebug] = {};
        setViewLayout(layouts[layoutDebug]);
    } else {
        layouts[layoutDefault] = {};
        setViewLayout(layouts[layoutDefault]);
    }
}

void MainWindow::onActionNewTriggered()
{
    // Create a new Cutter process
    static_cast<CutterApplication *>(qApp)->launchNewInstance();
}

void MainWindow::onActionSaveTriggered()
{
    showProjectSaveError(saveProject(nullptr));
}

void MainWindow::onActionSaveAsTriggered()
{
    showProjectSaveError(saveProjectAs(nullptr));
}

void MainWindow::onActionRunScriptTriggered()
{
    QFileDialog dialog(this);
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setViewMode(QFileDialog::Detail);
    dialog.setDirectory(QDir::home());

    const QString &fileName =
            QDir::toNativeSeparators(dialog.getOpenFileName(this, tr("Select Rizin script")));
    if (fileName.isEmpty()) { // Cancel was pressed
        return;
    }

    auto *runScriptTask = new RunScriptTask(session);
    runScriptTask->setFileName(fileName);

    const AsyncTask::Ptr runScriptTaskPtr(runScriptTask);

    auto *taskDialog = new AsyncTaskDialog(runScriptTaskPtr, this);
    taskDialog->setInterruptOnClose(true);
    taskDialog->setAttribute(Qt::WA_DeleteOnClose);
    taskDialog->show();

    session->getAsyncTaskManager()->start(runScriptTaskPtr);
}

void MainWindow::onActionMapTriggered()
{
    MapFileDialog dialog(session, this);
    dialog.exec();
}

void MainWindow::toggleResponsive(bool maybe)
{
    this->responsive = maybe;
    // Save options in settings
    QSettings settings;
    settings.setValue("responsive", this->responsive);
}

void MainWindow::onActionTabsOnTopTriggered()
{
    this->onActionTabsTriggered();
}

void MainWindow::onActionResetSettingsTriggered()
{
    const QMessageBox::StandardButton ret = (QMessageBox::StandardButton)QMessageBox::question(
            this, APPNAME, tr("Do you really want to clear all settings?"),
            QMessageBox::Ok | QMessageBox::Cancel);
    if (ret == QMessageBox::Ok) {
        Config()->resetAll();
        readSettings();
        setViewLayout(getViewLayout(session->debug()->isCurrentlyDebugging() ? layoutDebug
                                                                             : layoutDefault));
    }
}

void MainWindow::onActionQuitTriggered()
{
    close();
}

void MainWindow::onActionBackwardTriggered()
{
    LOCK(session, { rizin->seekPrev(); });
}

void MainWindow::onActionForwardTriggered()
{
    LOCK(session, { rizin->seekNext(); });
}

void MainWindow::onActionDisasAddCommentTriggered()
{
    CommentsDialog c(this);
    c.exec();
}

void MainWindow::onActionRefreshContentsTriggered()
{
    refreshAll();
}

void MainWindow::onActionPreferencesTriggered()
{
    if (!findChild<PreferencesDialog *>()) {
        auto dialog = new PreferencesDialog(session, this);
        dialog->show();
    }
}

void MainWindow::onActionTabsTriggered()
{
    tabsOnTop = !tabsOnTop;
    setTabLocation();
}

void MainWindow::onActionBaseFindTriggered()
{
    auto dialog = new BaseFindDialog(session, this);
    dialog->show();
}

void MainWindow::onActionAboutTriggered()
{
    auto *a = new AboutDialog(session, this);
    a->setAttribute(Qt::WA_DeleteOnClose);
    a->open();
}

void MainWindow::onActionIssueTriggered()
{
    openIssue(session);
}

void MainWindow::documentationClicked()
{
    QDesktopServices::openUrl(QUrl("https://cutter.re/docs/user-docs"));
}

void MainWindow::onActionRefreshPanelsTriggered()
{
    this->refreshAll();
}

void MainWindow::onActionAnalyzeTriggered() const
{
    auto *analysisTask = new AnalysisTask(session);
    InitialOptions options;
    options.analysisCmd = { { "aaa", QT_TRANSLATE_NOOP("InitialOptionsDialog", "Auto analysis") } };
    analysisTask->setOptions(options);
    const AsyncTask::Ptr analysisTaskPtr(analysisTask);

    auto *taskDialog = new AsyncTaskDialog(analysisTaskPtr);
    taskDialog->setInterruptOnClose(true);
    taskDialog->setAttribute(Qt::WA_DeleteOnClose);
    taskDialog->show();
    connect(analysisTask, &AnalysisTask::finished, this, &MainWindow::refreshAll);

    session->getAsyncTaskManager()->start(analysisTaskPtr);
}

void MainWindow::onActionImportPdbTriggered()
{
    QFileDialog dialog(this);
    dialog.setWindowTitle(tr("Select PDB file"));
    dialog.setNameFilters({ tr("PDB file (*.pdb)"), tr("All files (*)") });

    if (!dialog.exec()) {
        return;
    }

    const QString &pdbFile = QDir::toNativeSeparators(dialog.selectedFiles().first());

    if (!pdbFile.isEmpty()) {
        LOCK(session, { rizin->loadPDB(pdbFile); });
        session->message(tr("%1 loaded.").arg(pdbFile));
        this->refreshAll();
    }
}

void MainWindow::onActionExportAsCodeTriggered()
{
    QStringList filters;
    QMap<QString, RzLangByteArrayType> typMap;
    const bool bigEndian = LOCK(session, { return rizin->getConfigb("big_endian"); });

    filters << tr("C uin8_t array (*.c)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_C_CPP_BYTES;

#define TYPE_BIG_ENDIAN(type, big_endian) big_endian ? type##_BE : type##_LE

    filters << tr("C uin16_t array (*.c)");
    typMap[filters.last()] = TYPE_BIG_ENDIAN(RZ_LANG_BYTE_ARRAY_C_CPP_HALFWORDS, bigEndian);
    filters << tr("C uin32_t array (*.c)");
    typMap[filters.last()] = TYPE_BIG_ENDIAN(RZ_LANG_BYTE_ARRAY_C_CPP_WORDS, bigEndian);
    filters << tr("C uin64_t array (*.c)");
    typMap[filters.last()] = TYPE_BIG_ENDIAN(RZ_LANG_BYTE_ARRAY_C_CPP_DOUBLEWORDS, bigEndian);

#undef TYPE_BIG_ENDIAN

    filters << tr("Go array (*.go)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_GOLANG;
    filters << tr("Java array (*.java)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_JAVA;
    filters << tr("JSON array (*.json)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_JSON;
    filters << tr("Kotlin array (*.kt)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_KOTLIN;

    filters << tr("Javascript array (*.js)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_NODEJS;
    filters << tr("ObjectiveC array (*.m)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_OBJECTIVE_C;
    filters << tr("Python array (*.py)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_PYTHON;
    filters << tr("Rust array (*.rs)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_RUST;

    filters << tr("Swift array (*.swift)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_SWIFT;
    filters << tr("Print 'wx' Rizin commands (*.rz)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_RIZIN;
    filters << tr("Shell-script that reconstructs the bin (*.sh)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_BASH;
    filters << tr("GAS .byte blob (*.asm, *.s)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_ASM;

    filters << tr("Yara (*.yar)");
    typMap[filters.last()] = RZ_LANG_BYTE_ARRAY_YARA;
    /* special case */
    const QString instructionsInComments = tr(".bytes with instructions in comments (*.txt)");
    filters << instructionsInComments;

    QFileDialog dialog(this, tr("Export as code"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters(filters);
    dialog.selectFile("dump");
    dialog.setDefaultSuffix("c");
    if (!dialog.exec()) {
        return;
    }

    QFile file(dialog.selectedFiles()[0]);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        qWarning() << tr("Can't open file");
        return;
    }

    const auto string = LOCK(session, {
        TempConfig tempConfig(rizin);
        tempConfig.set("io.va", false);
        auto ps = rizin->seekTemp(0);
        auto rc = rizin.core();
        const auto size = static_cast<int>(rz_io_fd_size(rc->io, rc->file->fd));
        auto buffer = std::vector<ut8>(size);
        if (!rz_io_read_at_mapped(rc->io, 0, buffer.data(), size)) {
            return fromOwned(static_cast<char *>(nullptr));
        }
        return fromOwned(dialog.selectedNameFilter() != instructionsInComments
                                 ? rz_lang_byte_array(buffer.data(), size,
                                                      typMap[dialog.selectedNameFilter()])
                                 : rz_core_print_bytes_with_inst(rc, buffer.data(), 0, size));
    });
    if (!string) {
        return;
    }
    QTextStream fileOut(&file);
    fileOut << string.get();
}

void MainWindow::onActionApplySigFromFileTriggered()
{
    QStringList filters;
    filters << tr("Signature File (*.sig)");
    filters << tr("Pattern File (*.pat)");

    QFileDialog dialog(this);
    dialog.setWindowTitle(tr("Apply Signature From File"));
    dialog.setNameFilters(filters);

    if (!dialog.exec()) {
        return;
    }

    const QString &sigfile = QDir::toNativeSeparators(dialog.selectedFiles().first());

    if (!sigfile.isEmpty()) {
        LOCK(session, { rizin->applySignature(sigfile); });
        this->refreshAll();
    }
}

void MainWindow::onActionCreateNewSigTriggered()
{
    QStringList filters;
    filters << tr("Signature File (*.sig)");
    filters << tr("Pattern File (*.pat)");

    QFileDialog dialog(this, tr("Create New Signature File"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters(filters);
    dialog.selectFile("");
    dialog.setDefaultSuffix("sig");
    if (!dialog.exec()) {
        return;
    }

    const QString &sigfile = QDir::toNativeSeparators(dialog.selectedFiles().first());

    if (!sigfile.isEmpty()) {
        LOCK(session, { rizin->createSignature(sigfile); });
    }
}

void MainWindow::onActionGroupedDockDraggingTriggered(bool checked)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 7, 0)
    auto options = dockOptions();
    options.setFlag(QMainWindow::DockOption::GroupedDragging, checked);
    setDockOptions(options);
#else
    Q_UNUSED(checked);
#endif
}

void MainWindow::seekToFunctionLastInstruction()
{
    LOCK(session, { rizin->seek(rizin->getLastFunctionInstruction(rizin->getOffset())); });
}

void MainWindow::seekToFunctionStart()
{
    LOCK(session, { rizin->seek(rizin->getFunctionStart(rizin->getOffset())); });
}

void MainWindow::toggleDebugView()
{
    const MemoryWidgetType memType = getMemoryWidgetTypeToRestore();
    if (session->debug()->isCurrentlyDebugging()) {
        layouts[layoutDefault] = getViewLayout();
        setViewLayout(getViewLayout(layoutDebug));
        enableDebugWidgetsMenu(true);
    } else {
        layouts[layoutDebug] = getViewLayout();
        setViewLayout(getViewLayout(layoutDefault));
        enableDebugWidgetsMenu(false);
    }
    showMemoryWidget(memType);
}

void MainWindow::mousePressEvent(QMouseEvent *event)
{
    switch (event->button()) {
    case Qt::BackButton:
        LOCK(session, { rizin->seekPrev(); });
        break;
    case Qt::ForwardButton:
        LOCK(session, { rizin->seekNext(); });
        break;
    default:
        break;
    }
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    // For every create event - disable context help and proceed to next event check
    if (event->type() == QEvent::Create) {
        if (obj->isWidgetType()) {
            auto w = static_cast<QWidget *>(obj);
            w->setWindowFlags(w->windowFlags() & (~Qt::WindowContextHelpButtonHint));
        }
    }

    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::ForwardButton || mouseEvent->button() == Qt::BackButton) {
            mousePressEvent(mouseEvent);
            return true;
        }
    }
    return false;
}

bool MainWindow::event(QEvent *event)
{
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange
        || event->type() == QEvent::PaletteChange) {
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
        QMetaObject::invokeMethod(Config(), "refreshFont", Qt::ConnectionType::QueuedConnection);
#else
        QMetaObject::invokeMethod(Config(), &Configuration::refreshFont,
                                  Qt::ConnectionType::QueuedConnection);
#endif
    }
    return QMainWindow::event(event);
}

void MainWindow::messageBoxWarning(const QString &title, const QString &message)
{
    QMessageBox mb(this);
    mb.setIcon(QMessageBox::Warning);
    mb.setStandardButtons(QMessageBox::Ok);
    mb.setWindowTitle(title);
    mb.setText(message);
    mb.exec();
}

void MainWindow::chooseThemeIcons()
{
    // List of QActions which have alternative icons in different themes
    const QList<QPair<void *, QString>> kSupportedIconsNames {
        { ui->actionForward, QStringLiteral("arrow_right.svg") },
        { ui->actionBackward, QStringLiteral("arrow_left.svg") },
    };

    // Set the correct icon for the QAction
    qhelpers::setThemeIcons(kSupportedIconsNames, [](void *obj, const QIcon &icon) {
        static_cast<QAction *>(obj)->setIcon(icon);
    });
}

void MainWindow::onZoomIn()
{
    Config()->setZoomFactor(Config()->getZoomFactor() + 0.1);
}

void MainWindow::onZoomOut()
{
    Config()->setZoomFactor(Config()->getZoomFactor() - 0.1);
}

void MainWindow::onZoomReset()
{
    Config()->setZoomFactor(1.0);
}

QMenu *MainWindow::getContextMenuExtensions(ContextMenuType type)
{
    switch (type) {
    case ContextMenuType::Disassembly:
        return disassemblyContextMenuExtensions;
    case ContextMenuType::Addressable:
        return addressableContextMenuExtensions;
    default:
        return nullptr;
    }
}

void MainWindow::setAvailableIOModeOptions()
{
    switch (ioModesController.getIOMode()) {
    case IOModesController::Mode::WRITE:
        ui->actionWriteMode->setChecked(true);
        break;
    case IOModesController::Mode::CACHE:
        ui->actionCacheMode->setChecked(true);
        break;
    default:
        ui->actionReadOnly->setChecked(true);
    }
}
