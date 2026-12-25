/**
 * @file test_RecentFiles.cpp
 * @brief The recent files in the new file dialog.
 *
 * Covers: NewFileDialog.
 */

#include "TestEnv.h"
#include "UiHelpers.h"
#include "common/Configuration.h"
#include "dialogs/InitialOptionsDialog.h"
#include "dialogs/NewFileDialog.h"

#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QTest>

namespace {

/**
 * @brief Opens text with the IO plugin uri and cancels the @ref InitialOptionsDialog.
 * @return the new file dialog that comes back, or nullptr
 */
NewFileDialog *openAndCancel(const QString &uri, const QString &text)
{
    QPointer<NewFileDialog> dialog = CutterTest::findVisibleTopLevel<NewFileDialog>();
    if (!dialog) {
        return nullptr;
    }
    auto *ioPlugin = dialog->findChild<QComboBox *>("ioPlugin");
    const int index = ioPlugin ? ioPlugin->findText(uri) : -1;
    if (index < 0) {
        return nullptr;
    }
    ioPlugin->setCurrentIndex(index);
    if (!CutterTest::setLineEditText(dialog, "newFileEdit", text)
        || !CutterTest::clickButton(dialog, "loadFileButton")) {
        return nullptr;
    }

    InitialOptionsDialog *options = nullptr;
    if (!QTest::qWaitFor([&]() {
            return (options = CutterTest::findVisibleTopLevel<InitialOptionsDialog>());
        })) {
        return nullptr;
    }
    CutterTest::clickButton(options, "cancelButton");

    NewFileDialog *next = nullptr;
    QTest::qWaitFor([&]() {
        next = CutterTest::findVisibleTopLevel<NewFileDialog>();
        return next && next != dialog;
    });
    return next != dialog ? next : nullptr;
}

QStringList recentTexts(NewFileDialog *dialog)
{
    QStringList texts;
    auto *list = dialog->findChild<QListWidget *>("recentsListWidget");
    for (int i = 0; list && i < list->count(); i++) {
        texts << list->item(i)->text();
    }
    return texts;
}

} // namespace

class TestRecentFiles : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void uriKeptAsTyped();
};

void TestRecentFiles::init()
{
    QTRY_VERIFY(CutterTest::findVisibleTopLevel<NewFileDialog>());
}

void TestRecentFiles::cleanup()
{
    if (auto *options = CutterTest::findVisibleTopLevel<InitialOptionsDialog>()) {
        CutterTest::clickButton(options, "cancelButton");
    }
    Config()->setRecentFiles({});
}

/**
 * @brief A recent zip:// entry stays in the list and reopens exactly as typed.
 *
 * Regression: entries that weren't files on disk disappeared from the list. On Windows,
 * "archive.zip//member" also became "archive.zip\\member", which rizin can't open.
 *
 * To reproduce: open `zip://<path>//<member>`, cancel the options, and look at the recent files.
 */
void TestRecentFiles::uriKeptAsTyped()
{
    const QString member = "dir/app.zip//lib/x.so";

    NewFileDialog *dialog = openAndCancel("zip://", member);
    QVERIFY(dialog);
    QCOMPARE(recentTexts(dialog).value(0), "zip://" + member);

    auto *list = dialog->findChild<QListWidget *>("recentsListWidget");
    list->setCurrentRow(0);
    QCOMPARE(dialog->findChild<QComboBox *>("ioPlugin")->currentText(), QString("zip://"));
    QCOMPARE(dialog->findChild<QLineEdit *>("newFileEdit")->text(), member);
}

CUTTER_APP_TEST_MAIN(TestRecentFiles)
#include "test_RecentFiles.moc"
