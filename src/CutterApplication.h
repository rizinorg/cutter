#ifndef CUTTERAPPLICATION_H
#define CUTTERAPPLICATION_H

#include "core/MainWindow.h"

#include <QApplication>
#include <QEvent>
#include <QList>
#include <QProxyStyle>

enum class AutomaticAnalysisLevel : ut8 { Ask, None, AAA, AAAA };

struct CutterCommandLineOptions
{
    QStringList args;
    AutomaticAnalysisLevel analysisLevel = AutomaticAnalysisLevel::Ask;
    InitialOptions fileOpenOptions;
    QString pythonHome;
    bool outputRedirectionEnabled = true;
    bool enableCutterPlugins = true;
    bool enableRizinPlugins = true;
};

/**
 * @brief Main application class for Cutter
 */
class CUTTER_EXPORT CutterApplication : public QApplication
{
    Q_OBJECT

public:
    CutterApplication(int &argc, char **argv);
    ~CutterApplication();

    MainWindow *getMainWindow() { return mainWindow; }

    void launchNewInstance(const QStringList &args = {});

    InitialOptions getInitialOptions() const { return clOptions.fileOpenOptions; }
    /**
     * @brief Whether new sessions should load rizin plugins (false with --no-rizin-plugins)
     */
    bool rizinPluginsEnabled() const { return clOptions.enableRizinPlugins; }
    void setInitialOptions(const InitialOptions &options) { clOptions.fileOpenOptions = options; }
    QStringList getArgs() const;

    /* Decompilers */
    // TODO: add impl
    QList<Decompiler *> getDecompilers();
    Decompiler *getDecompilerById(const QString &id);

    /**
     * Register a new decompiler
     *
     * The decompiler must have a unique id, otherwise this method will fail.
     * The decompiler's parent will be set to this RizinWrapper instance, so it will automatically
     * be freed later.
     *
     * @return whether the decompiler was registered successfully
     */
    bool registerDecompiler(Decompiler *decompiler);

protected:
    bool event(QEvent *e);

private:
    /**
     * @brief Load and translations depending on Language settings
     * @return true on success
     */
    bool loadTranslations();
    /**
     * @brief Parse commandline options and store them in a structure.
     * @return false if options have error
     */
    bool parseCommandLineOptions();

private:
    bool fileAlreadyDropped;
    MainWindow *mainWindow = nullptr;
    CutterCommandLineOptions clOptions;

    QList<Decompiler *> decompilers;
};

/**
 * @brief CutterProxyStyle is used to force shortcuts displaying in context menu
 */
class CutterProxyStyle : public QProxyStyle
{
    Q_OBJECT
public:
    /**
     * @brief it is enough to get notification about QMenu polishing to force shortcut displaying
     */
    void polish(QWidget *widget) override;
};

#endif // CUTTERAPPLICATION_H
