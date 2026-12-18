#include "dialogs/NewFileDialog.h"

#include "InitialOptionsDialog.h"
#include "common/Helpers.h"
#include "common/HighDpiPixmap.h"
#include "core/MainWindow.h"
#include "dialogs/AboutDialog.h"
#include "ui_NewFileDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QtGui>

// IO plugin for plain files, every other one takes a URI argument instead of a path
static const QString plainFileUri = QStringLiteral("file://");

// IO plugins that don't work in Cutter, so they aren't shown in the IO list
static const QSet<QString> hiddenIoUris = {
    // cutter's own memory. Reading it is also broken in rizin
    QStringLiteral("self://"),
    // "fd://N" opens file descriptor N of Cutter's own process ("handle://N" on Windows).
    // In the CLI a shell can open a file and pass its descriptor down (`rizin fd://3 3<file`).
    // Cutter inherits no such descriptor, so N would be one of Cutter's own files
    QStringLiteral("fd://"),
    QStringLiteral("handle://"),
};

const int NewFileDialog::maxRecentFiles;

static QColor getColorFor(int pos)
{
    static const QList<QColor> colors = {
        QColor(29, 188, 156), // Turquoise
        QColor(52, 152, 219), // Blue
        QColor(155, 89, 182), // Violet
        QColor(52, 73, 94), // Grey
        QColor(231, 76, 60), // Red
        QColor(243, 156, 17) // Orange
    };
    return colors[pos % colors.size()];
}

static QIcon getIconFor(const QString &str, int pos)
{
    // Add to the icon list
    const int w = 64;
    const int h = 64;

    HighDpiPixmap pixmap(w, h);
    pixmap.fill(Qt::transparent);

    QPainter pixPaint(&pixmap);
    pixPaint.setPen(Qt::NoPen);
    pixPaint.setRenderHint(QPainter::Antialiasing);
    pixPaint.setBrush(getColorFor(pos));
    pixPaint.drawEllipse(1, 1, w - 2, h - 2);
    pixPaint.setPen(Qt::white);
    QFont font = Config()->getBaseFont();
    font.setBold(true);
    font.setPointSize(18);
    pixPaint.setFont(font);
    pixPaint.drawText(0, 0, w, h - 2, Qt::AlignCenter, QString(str).toUpper().mid(0, 2));
    return QIcon(pixmap);
}

NewFileDialog::NewFileDialog(MainWindow *main)
    : QDialog(nullptr), // no parent on purpose, using main causes weird positioning
      ui(new Ui::NewFileDialog),
      main(main)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & (~Qt::WindowContextHelpButtonHint));
    setAcceptDrops(true);
    ui->recentsListWidget->addAction(ui->actionRemoveItem);
    ui->recentsListWidget->addAction(ui->actionClearAll);
    ui->projectsListWidget->addAction(ui->actionRemoveProject);
    ui->projectsListWidget->addAction(ui->actionClearProjects);
    ui->logoSvgWidget->load(Config()->getLogoFile());

    fillRecentFilesList();
    fillIOPluginsList();
    fillProjectsList();

    // Set last clicked tab
    ui->tabWidget->setCurrentIndex(Config()->getNewFileLastClicked());

    /* Set focus on the TextInput */
    ui->newFileEdit->setFocus();

    /* Install an event filter for shellcode text edit to enable ctrl+return event */
    ui->shellcodeText->installEventFilter(this);

    updateLoadProjectButton();

    connect(ui->loadFileButton, &QPushButton::clicked, this,
            &NewFileDialog::onLoadFileButtonClicked);
    connect(ui->selectFileButton, &QPushButton::clicked, this,
            &NewFileDialog::onSelectFileButtonClicked);
    connect(ui->recentsListWidget, &QListWidget::itemClicked, this,
            &NewFileDialog::onRecentsListWidgetItemClicked);
    connect(ui->recentsListWidget, &QListWidget::currentItemChanged, this,
            &NewFileDialog::onRecentsListWidgetCurrentItemChanged);
    connect(ui->recentsListWidget, &QListWidget::itemDoubleClicked, this,
            &NewFileDialog::onRecentsListWidgetItemDoubleClicked);
    connect(ui->selectProjectFileButton, &QPushButton::clicked, this,
            &NewFileDialog::onSelectProjectFileButtonClicked);
    connect(ui->loadProjectButton, &QPushButton::clicked, this,
            &NewFileDialog::onLoadProjectButtonClicked);
    connect(ui->projectFileEdit, &QLineEdit::textChanged, this,
            &NewFileDialog::onProjectFileEditTextChanged);
    connect(ui->projectsListWidget, &QListWidget::itemClicked, this,
            &NewFileDialog::onProjectsListWidgetItemClicked);
    connect(ui->projectsListWidget, &QListWidget::itemDoubleClicked, this,
            &NewFileDialog::onProjectsListWidgetItemDoubleClicked);
    connect(ui->shellcodeButton, &QPushButton::clicked, this,
            &NewFileDialog::onShellcodeButtonClicked);
    connect(ui->aboutButton, &QPushButton::clicked, this, &NewFileDialog::onAboutButtonClicked);
    connect(ui->tabWidget, &QTabWidget::currentChanged, this,
            &NewFileDialog::onTabWidgetCurrentChanged);
    connect(ui->newFileEdit, &QLineEdit::returnPressed, this,
            &NewFileDialog::onLoadFileButtonClicked);
    connect(ui->projectFileEdit, &QLineEdit::returnPressed, this,
            &NewFileDialog::onLoadProjectButtonClicked);
    connect(ui->actionRemoveItem, &QAction::triggered, this,
            &NewFileDialog::onActionRemoveItemTriggered);
    connect(ui->actionClearAll, &QAction::triggered, this,
            &NewFileDialog::onActionClearAllTriggered);
    connect(ui->actionRemoveProject, &QAction::triggered, this,
            &NewFileDialog::onActionRemoveProjectTriggered);
    connect(ui->actionClearProjects, &QAction::triggered, this,
            &NewFileDialog::onActionClearProjectsTriggered);
}

NewFileDialog::~NewFileDialog() {}

void NewFileDialog::onLoadFileButtonClicked()
{
    loadFile(ui->newFileEdit->text());
}

void NewFileDialog::onSelectFileButtonClicked()
{
    const QString currentDir = Config()->getRecentFolder();
    const QString &fileName = QDir::toNativeSeparators(
            QFileDialog::getOpenFileName(this, tr("Select file"), currentDir));

    if (!fileName.isEmpty()) {
        ui->newFileEdit->setText(fileName);
        ui->loadFileButton->setFocus();
        Config()->setRecentFolder(QFileInfo(fileName).absolutePath());
    }
}

void NewFileDialog::onSelectProjectFileButtonClicked()
{
    const QString &fileName =
            QDir::toNativeSeparators(QFileDialog::getOpenFileName(this, tr("Open Project")));

    if (!fileName.isEmpty()) {
        ui->projectFileEdit->setText(fileName);
        ui->loadProjectButton->setFocus();
    }
}

void NewFileDialog::onLoadProjectButtonClicked()
{
    loadProject(ui->projectFileEdit->text());
}

void NewFileDialog::onShellcodeButtonClicked()
{
    const QString shellcode = ui->shellcodeText->toPlainText();
    QString extractedCode = "";
    static const QRegularExpression rx("([0-9a-f]{2})", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator i = rx.globalMatch(shellcode);
    while (i.hasNext()) {
        const QRegularExpressionMatch match = i.next();
        extractedCode.append(match.captured(1));
    }
    const int size = extractedCode.size() / 2;
    if (size > 0) {
        loadShellcode(extractedCode, size);
    }
}

void NewFileDialog::onRecentsListWidgetItemClicked(QListWidgetItem *item)
{
    updateSelectionFromItem(item);
}

void NewFileDialog::onRecentsListWidgetCurrentItemChanged(QListWidgetItem *current)
{
    updateSelectionFromItem(current);
}

void NewFileDialog::onRecentsListWidgetItemDoubleClicked(QListWidgetItem *item)
{
    const QStringList sitem = item->data(Qt::UserRole).toStringList();
    loadFile(sitem.at(1));
}

void NewFileDialog::onProjectFileEditTextChanged()
{
    updateLoadProjectButton();
}

void NewFileDialog::onProjectsListWidgetItemClicked(QListWidgetItem *item)
{
    ui->projectFileEdit->setText(item->data(Qt::UserRole).toStringList().at(1));
}

void NewFileDialog::onProjectsListWidgetItemDoubleClicked(QListWidgetItem *item)
{
    loadProject(item->data(Qt::UserRole).toStringList().at(1));
}

void NewFileDialog::onAboutButtonClicked()
{
    auto *a = new AboutDialog(this);
    a->setAttribute(Qt::WA_DeleteOnClose);
    a->open();
}

void NewFileDialog::onActionRemoveItemTriggered()
{
    // Remove selected item from recents list
    const QListWidgetItem *item = ui->recentsListWidget->currentItem();
    if (item == nullptr) {
        return;
    }
    const QStringList sitem = item->data(Qt::UserRole).toStringList();
    const RecentFileEntry file = { sitem.at(0), sitem.at(1) };
    QList<RecentFileEntry> files = Config()->getRecentFiles();
    files.removeAll(file);
    Config()->setRecentFiles(files);
    ui->recentsListWidget->takeItem(ui->recentsListWidget->currentRow());
    ui->newFileEdit->clear();
}

void NewFileDialog::onActionClearAllTriggered()
{
    Config()->setRecentFiles({});
    ui->recentsListWidget->clear();
    ui->newFileEdit->clear();
}

void NewFileDialog::onActionRemoveProjectTriggered()
{
    const QListWidgetItem *item = ui->projectsListWidget->currentItem();
    if (item == nullptr) {
        return;
    }
    const QString sitem = item->data(Qt::UserRole).toString();
    const RecentFileEntry project = { "", sitem };
    QList<RecentFileEntry> files = Config()->getRecentProjects();
    files.removeAll(project);
    Config()->setRecentProjects(files);
    ui->projectsListWidget->takeItem(ui->projectsListWidget->currentRow());
    ui->projectFileEdit->clear();
}

void NewFileDialog::onActionClearProjectsTriggered()
{
    Config()->setRecentProjects({});
    ui->projectsListWidget->clear();
    ui->projectFileEdit->clear();
}

void NewFileDialog::dragEnterEvent(QDragEnterEvent *event)
{
    // Accept drag & drop events only if they provide a URL
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void NewFileDialog::dropEvent(QDropEvent *event)
{
    // Accept drag & drop events only if they provide a URL
    if (event->mimeData()->urls().count() == 0) {
        qWarning() << "No URL in drop event, ignoring it.";
        return;
    }

    event->acceptProposedAction();
    loadFile(event->mimeData()->urls().first().toLocalFile());
}

/**
 * @brief Add the existing files, and the entries of other IO plugins, from the list to the widget.
 * @return the list without missing files and hidden IO plugins
 */
static QList<RecentFileEntry> fillFilesList(QListWidget *widget,
                                            const QList<RecentFileEntry> &files)
{
    QList<RecentFileEntry> updatedFiles = files;

    QMutableListIterator<RecentFileEntry> it(updatedFiles);
    int i = 0;
    while (it.hasNext()) {
        // Get the file name
        const RecentFileEntry &file = it.next();
        const QString &ioMode = file.ioMode;

        // its IO plugin isn't listed anymore, so it can't be reopened
        if (hiddenIoUris.contains(ioMode)) {
            it.remove();
            continue;
        }

        // other IO plugins take a URI argument ("archive.zip//member", "host:port"), not a file
        // path, so it can't be checked on disk - show it as it was typed
        if (!ioMode.isEmpty() && ioMode != plainFileUri) {
            const QString uri = ioMode + file.path;
            auto *item = new QListWidgetItem(getIconFor(uri, i++), uri);
            item->setData(Qt::UserRole, QStringList { ioMode, file.path });
            widget->addItem(item);
            continue;
        }

        const QString &path = QDir::toNativeSeparators(file.path);
        const QString homepath = QDir::homePath();
        const QString basename = path.section(QDir::separator(), -1);

        QString filenameHome = path;
        filenameHome.replace(homepath, "~");
        filenameHome.replace(basename, "");
        filenameHome.chop(1); // Remove last character that will be a path separator
        // Get file info
        const QFileInfo info(path);
        if (!info.exists()) {
            it.remove();
        } else {
            // Format the text
            const QString text =
                    QString("%1\n%2\nSize: %3")
                            .arg(basename, filenameHome, qhelpers::formatByteCount(info.size()));
            auto *item = new QListWidgetItem(getIconFor(basename, i++), text);

            // add the item to the file list
            const QStringList fullpath = { ioMode, path };
            item->setData(Qt::UserRole, fullpath);
            widget->addItem(item);
        }
    }
    return updatedFiles;
}

bool NewFileDialog::fillRecentFilesList()
{
    QList<RecentFileEntry> files = Config()->getRecentFiles();
    files = fillFilesList(ui->recentsListWidget, files);
    // Removed files were deleted from the stringlist. Save it again.
    Config()->setRecentFiles(files);
    return !files.isEmpty();
}

bool NewFileDialog::fillProjectsList()
{
    QList<RecentFileEntry> files = Config()->getRecentProjects();
    files = fillFilesList(ui->projectsListWidget, files);
    Config()->setRecentProjects(files);
    return !files.isEmpty();
}

void NewFileDialog::fillIOPluginsList()
{
    ui->ioPlugin->clear();
    ui->ioPlugin->addItem(plainFileUri);
    ui->ioPlugin->setItemData(0, tr("Open a file without additional options/settings."),
                              Qt::ToolTipRole);

    int index = 1;
    const QList<RzIOPluginDescription> ioPlugins = Core()->getRIOPluginDescriptions();
    for (const RzIOPluginDescription &plugin : ioPlugins) {
        // Hide debug plugins
        if (plugin.permissions.contains('d')) {
            continue;
        }
        const auto &uris = plugin.uris;
        for (const auto &uri : uris) {
            if (uri == plainFileUri || hiddenIoUris.contains(uri)) {
                continue;
            }
            ui->ioPlugin->addItem(uri);
            ui->ioPlugin->setItemData(index, plugin.description, Qt::ToolTipRole);
            index++;
        }
    }
}

void NewFileDialog::updateLoadProjectButton()
{
    ui->loadProjectButton->setEnabled(!ui->projectFileEdit->text().trimmed().isEmpty());
}

void NewFileDialog::loadFile(const QString &filename)
{
    const bool isFileless = ui->checkBoxFilelessOpen->isChecked();
    QString ioFile;
    if (!isFileless) {
        // only a plain file path gets native separators
        const bool plainFile = ui->ioPlugin->currentText() == plainFileUri;
        const QString nativeFn = plainFile ? QDir::toNativeSeparators(filename) : filename;
        if (plainFile && !Core()->tryFile(nativeFn, false)) {
            QMessageBox msgBox(this);
            msgBox.setText(tr("Select a new program or a previous one before continuing."));
            msgBox.exec();
            return;
        }

        const QString ioMode = ui->ioPlugin->currentText();
        ioFile = ioMode + nativeFn;

        // Add file to recent file list
        const RecentFileEntry file = { ioMode, nativeFn };
        QList<RecentFileEntry> files = Config()->getRecentFiles();
        files.removeAll(file);
        files.prepend(file);
        while (files.size() > maxRecentFiles) {
            files.removeLast();
        }
        Config()->setRecentFiles(files);
    }

    // Close dialog and open MainWindow/InitialOptionsDialog
    InitialOptions options;
    options.filename = ioFile;
    main->openNewFile(options, isFileless);

    close();
}

void NewFileDialog::loadProject(const QString &project)
{
    auto *main = new MainWindow();
    if (!main->openProject(project)) {
        return;
    }
    close();
}

void NewFileDialog::loadShellcode(const QString &shellcode, const int size)
{
    auto *main = new MainWindow();
    InitialOptions options;
    options.filename = QString("malloc://%1").arg(size);
    options.shellcode = shellcode;
    main->openNewFile(options);
    close();
}

void NewFileDialog::onTabWidgetCurrentChanged(int index)
{
    Config()->setNewFileLastClicked(index);
}

bool NewFileDialog::eventFilter(QObject * /*obj*/, QEvent *event)
{
    const QString shellcode = ui->shellcodeText->toPlainText();
    QString extractedCode = "";
    static const QRegularExpression rx("([0-9a-f]{2})", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator i = rx.globalMatch(shellcode);
    int size = 0;

    if (event->type() == QEvent::KeyPress) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);

        // Confirm comment by pressing Ctrl/Cmd+Return
        if ((keyEvent->modifiers() & Qt::ControlModifier)
            && ((keyEvent->key() == Qt::Key_Enter) || (keyEvent->key() == Qt::Key_Return))) {
            while (i.hasNext()) {
                const QRegularExpressionMatch match = i.next();
                extractedCode.append(match.captured(1));
            }
            size = extractedCode.size() / 2;
            if (size > 0) {
                loadShellcode(extractedCode, size);
            }
            return true;
        }
    }

    return false;
}

void NewFileDialog::updateSelectionFromItem(QListWidgetItem *item)
{
    if (!item) {
        return;
    }
    const QStringList sitem = item->data(Qt::UserRole).toStringList();
    ui->ioPlugin->setCurrentIndex(ui->ioPlugin->findText(sitem.at(0)));
    ui->newFileEdit->setText(sitem.at(1));
}
