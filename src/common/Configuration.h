#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <QFont>
#include <QSettings>

#include "core/sessions/Session.h"

#define Config() (Configuration::instance())
#define ConfigColor(x) Config()->getColor(x)

#ifdef CUTTER_ENABLE_KSYNTAXHIGHLIGHTING
namespace KSyntaxHighlighting {
class Repository;
class Theme;
}
#endif

class QSyntaxHighlighter;
class QTextDocument;

enum ColorFlags : ut8 {
    LightFlag = 1,
    DarkFlag = 2,
    DualColor = LightFlag | DarkFlag,
};

struct CutterInterfaceTheme
{
    QString name;
    ColorFlags flag;
};

struct RecentFileEntry
{
    QString ioMode;
    QString path;

    bool operator==(const RecentFileEntry &other) const
    {
        return ioMode == other.ioMode && path == other.path;
    }
};

/**
 * @brief Singleton class to save and load all of the configuration values
 */
class CUTTER_EXPORT Configuration : public QObject
{
    Q_OBJECT
private:
    QPalette nativePalette;
    QSettings s;
    static Configuration *ptr;

#ifdef CUTTER_ENABLE_KSYNTAXHIGHLIGHTING
    KSyntaxHighlighting::Repository *kSyntaxHighlightingRepository;
#endif
    bool outputRedirectEnabled = true;

    Configuration();
    // Colors
    void loadBaseThemeNative();
    void loadBaseThemeDark();
    void loadNativeStylesheet();
    void loadLightStylesheet();
    void loadDarkStylesheet();
    void loadMidnightStylesheet();

    /**
     * @brief Sets Cutter's colors from the given color theme
     */
    void loadCutterColors(const QString &theme);

public:
    static const QList<CutterInterfaceTheme> &cutterInterfaceThemesList();
    static const QHash<QString, ColorFlags> relevantThemes;
    static const QHash<QString, QHash<ColorFlags, QColor>> cutterOptionColors;

    // Functions
    static Configuration *instance();

    /**
     * @brief Applies the app-wide settings (interface theme, Cutter colors and syntax highlighting)
     *
     * Cutter's colors are read from the rizin palette, so call @ref applyTo() on a session first.
     */
    void loadInitial();
    /**
     * @brief Applies the rizin side of the settings to a session, color theme and asm options.
     *
     * @see loadInitial()
     */
    void applyTo(Session *session);
    /**
     * @brief Applies the saved color theme to @p session
     */
    void applyColorTheme(Session *session);

    void resetAll();

    // Auto update
    bool getAutoUpdateEnabled() const;
    void setAutoUpdateEnabled(bool au);

    // Languages
    QLocale getCurrLocale() const;
    void setLocale(const QLocale &l);
    bool setLocaleByName(const QString &language);
    struct LangInfo
    {
        QString name;
        QLocale locale;
    };
    /**
     * @brief this function will gather and return available translation for Cutter
     * @return a list of locales and their names
     */
    std::vector<LangInfo> getAvailableTranslations();

    // Fonts

    /**
     * @brief Gets the configured font set by the font selection box
     * @return the configured font
     */
    const QFont getBaseFont() const;

    /**
     * @brief Gets the configured font with the point size adjusted by the configured zoom
     * level (minimum of 10%)
     * @return the configured font size adjusted by zoom level
     */
    const QFont getFont() const;
    void setFont(const QFont &font);
    qreal getZoomFactor() const;
    void setZoomFactor(qreal zoom);

    // Colors
    bool windowColorIsDark();
    static bool nativeWindowIsDark();
    void setLastThemeOf(const CutterInterfaceTheme &currInterfaceTheme, const QString &theme);
    QString getLastThemeOf(const CutterInterfaceTheme &currInterfaceTheme) const;
    void setInterfaceTheme(int theme);
    int getInterfaceTheme() { return s.value("ColorPalette", 0).toInt(); }

    const CutterInterfaceTheme *getCurrentTheme();

#ifdef CUTTER_ENABLE_KSYNTAXHIGHLIGHTING
    KSyntaxHighlighting::Repository *getKSyntaxHighlightingRepository();
    KSyntaxHighlighting::Theme getKSyntaxHighlightingTheme();
#endif
    QSyntaxHighlighter *createSyntaxHighlighter(QTextDocument *document);

    QString getRecentFolder();
    void setRecentFolder(const QString &dir);

    void setNewFileLastClicked(int lastClicked);
    int getNewFileLastClicked();

    /**
     * @brief Binary last picked in SubBinarySelectorDialog, preselected the next time. In the
     * format of @ref SubBinarySelectorDialog::subBinaryKey().
     */
    QString getLastSubBinary() const;
    void setLastSubBinary(const QString &key);

    // Images
    QString getLogoFile();

    // Asm Options
    void resetToDefaultAsmOptions();

    QString getColorTheme() const { return s.value("theme", "cutter").toString(); }
    void setColorTheme(const QString &theme);
    /**
     * @brief Change current color theme if it doesn't much native theme's darkness.
     */
    void adjustColorThemeDarkness();
    int colorThemeDarkness(const QString &colorTheme) const;

    /**
     * @brief Configuration::setColor sets the local Cutter configuration color
     * @param name Color Name
     * @param color The color you want to set
     */
    void setColor(const QString &name, const QColor &color);
    const QColor getColor(const QString &name) const;

    /**
     * @brief Get the saved value of an asm option, as applied to every new session
     *
     * Cutter's own code reads the live value from a session instead, which also reflects cutterrc.
     * Kept for plugins.
     */
    QVariant getConfigVar(const QString &key);
    bool getConfigBool(const QString &key);
    int getConfigInt(const QString &key);
    QString getConfigString(const QString &key);

    /**
     * @brief Set the value of a config var either to Rizin or settings, depending on the key.
     */
    void setConfig(const QString &key, const QVariant &value);
    bool isFirstExecution();

    /**
     * @return id of the last selected decompiler (see RizinWrapper::getDecompilerById)
     */
    QString getSelectedDecompiler();
    void setSelectedDecompiler(const QString &id);

    bool getDecompilerAutoRefreshEnabled();
    void setDecompilerAutoRefreshEnabled(bool enabled);

    void enableDecompilerAnnotationHighlighter(bool useDecompilerHighlighter);
    bool isDecompilerAnnotationHighlighterEnabled();

    // Graph
    int getGraphBlockMaxChars() const { return s.value("graph.maxcols", 100).toInt(); }
    void setGraphBlockMaxChars(int ch) { s.setValue("graph.maxcols", ch); }

    int getGraphMinFontSize() const { return s.value("graph.minfontsize", 4).toInt(); }

    void setGraphMinFontSize(int sz) { s.setValue("graph.minfontsize", sz); }

    /**
     * @brief Get the boolean setting for preview in Graph
     * @return True if preview checkbox is checked, false otherwise
     */
    bool getGraphPreview() { return s.value("graph.preview").toBool(); }
    /**
     * @brief Set the boolean setting for preview in Graph
     * @param checked is a boolean that represents the preview checkbox
     */
    void setGraphPreview(bool checked) { s.setValue("graph.preview", checked); }

    /**
     * @brief Getters and setters for the transaparent option state and scale factor for bitmap
     * graph exports.
     */
    bool getBitmapTransparentState();
    double getBitmapExportScaleFactor();
    void setBitmapTransparentState(bool inputValueGraph);
    void setBitmapExportScaleFactor(double inputValueGraph);
    void setGraphSpacing(QPoint blockSpacing, QPoint edgeSpacing);
    QPoint getGraphBlockSpacing();
    QPoint getGraphEdgeSpacing();

    /**
     * @brief Gets whether the entry offset of each block has to be displayed or not
     * @return true if the entry offset has to be displayed, false otherwise
     */
    bool getGraphBlockEntryOffset();

    /**
     * @brief Enable or disable the displaying of the entry offset in each graph block
     * @param enabled set this to true for displaying the entry offset in each graph block, false
     * otherwise
     */
    void setGraphBlockEntryOffset(bool enabled);

    /**
     * @brief Enable or disable Cutter output redirection.
     * Output redirection state can only be changed early during Cutter initialization.
     * Changing it later will have no effect
     * @param enabled set this to false for disabling output redirection
     */
    void setOutputRedirectionEnabled(bool enabled);
    bool getOutputRedirectionEnabled() const;

    void setPreviewValue(bool checked);
    bool getPreviewValue() const;

    // Strings

    /**
     * @brief Set whether to show raw strings in @ref StringsWidget
     */
    void setShowRawStrings(bool enabled);
    bool getShowRawStrings() const;

    void setConsoleWrapEnabled(bool enabled);
    bool getConsoleWrapEnabled() const;

    // Tooltip

    /**
     * @brief Show tooltips for known values of registers, variables, and memory when debugging
     */
    void setShowVarTooltips(bool enabled);
    bool getShowVarTooltips() const;

    // Recent Items

    /**
     * @brief Recently opened binaries, as shown in NewFileDialog.
     */
    QList<RecentFileEntry> getRecentFiles() const;
    void setRecentFiles(const QList<RecentFileEntry> &list);

    /**
     * @brief Recently opened projects, as shown in NewFileDialog.
     */
    QList<RecentFileEntry> getRecentProjects() const;
    void setRecentProjects(const QList<RecentFileEntry> &list);
    void addRecentProject(QString file);

    /**
     * @brief Recently used register profiles, as shown in the RegisterProfileDialog
     */
    QStringList getRecentRegProfiles() const;

    /**
     * @brief Sets the list of recently used register profiles
     * @param list List of serialized profile strings
     */
    void setRecentRegProfiles(const QStringList &list);

    /**
     * @brief Adds a profile to the top of recent profiles list
     * @param profile Serialized profile path to add
     */
    void addRecentRegProfile(const QString &profile);

    /**
     * @brief Removes all occurences of a profile from recent profiles list
     * @param profile Serialized profile path to remove
     */
    void removeRecentRegProfile(const QString &profile);

    // Interface

    /**
     * @brief Get the layout of the Functions widget.
     * @return The layout.
     */
    QString getFunctionsWidgetLayout();

    /**
     * @brief Set the layout of the Functions widget
     * @param layout The layout of the Functions widget, either horizontal or vertical.
     */
    void setFunctionsWidgetLayout(const QString &layout);

    /**
     * @brief Enable or disable the display of the legend in the navigation bar
     * @param enabled Set to true to show the legend, false to hide it
     */
    void setNavBarLegendEnabled(bool enabled);

    /**
     * @brief Check if the navigation bar legend is enabled
     * @return True if the legend is enabled, false otherwise
     */
    bool getNavBarLegendEnabled();

    /**
     * @brief Enable or disable the display of the Quick Filter by default in views
     * @param show Set to true to show the Quick Filter by default
     */
    void setShowQuickFilter(bool show);

    /**
     * @brief Check if the Quick Filter is set to be shown by default
     * @return True if the Quick Filter is shown by default, false otherwise
     */
    bool getShowQuickFilter() const;

    /**
     * @brief Enable or disable the visibility of the item count label within the Quick Filter
     * @param visible Set to true to show the item count, false to hide it
     */
    void setItemCountVisible(bool visible);

    /**
     * @brief Check if the item count label within the Quick Filter is set to be visible
     * @return True if the item count is visible, false otherwise
     */
    bool getItemCountVisible() const;

    /**
     * @brief Enable or disable the item count label automatically hiding on overflow within the
     * Quick Filter
     * @param value Set to true to auto hide the item count, false otherwise
     */
    void setItemCountAutoHide(bool value);

    /**
     * @brief Check if the item count label within the Quick Filter is set to automatically hide on
     * overflow
     * @return True if the item count is set to auto hide, false otherwise
     */
    bool getItemCountAutoHide() const;

    /**
     * @brief Enable or Disable default width of function name column in widgets
     *
     * Prevents long function names from excessively stretching the UI.
     * The default width is specified by @ref setFunctionNameColumnWidth
     */
    void setTruncateFunctionNameCol(bool value);
    bool getTruncateFunctionNameCol() const;

    /**
     * @brief Set the function name column width in pixels
     *
     * This is only used if @ref setTruncateFunctionNameCol is set to true
     */
    void setFunctionNameColWidth(int width);
    int getFunctionNameColWidth() const;

    /**
     * @brief Set whether to limit the number of entries when searching inside omnibar
     *
     * The limit is set through @ref setOmnibarEntriesCount
     * @param value True to set limit, false otherwise
     */
    void setOmnibarLimitEntries(bool value);
    bool getOmnibarLimitEntries() const;

    /**
     * @brief Set the default number of entries shown when searching inside omnibar
     * @param count Number of entries to be shown inside omnibar
     */
    void setOmnibarEntriesCount(int count);
    int getOmnibarEntriesCount() const;

    /**
     * @brief Number of entries to add to initial count when clicking on "Show More" inside omnibar
     * @param count Number of entries to add
     */
    void setOmnibarEntriesIncrement(int count);
    int getOmnibarEntriesIncrement() const;

public slots:
    void refreshFont();
signals:
    void fontsUpdated();
    void colorsUpdated();
    void interfaceThemeChanged();
    void itemCountOptionsChanged();
    void quickFilterOptionsChanged();
    void functionsOptionsChanged();
    /**
     * @brief The color theme changed, sessions should apply it with @ref applyColorTheme()
     */
    void colorThemeChanged();
    /**
     * @brief A rizin config variable changed, sessions should set it on their core
     */
    void rizinConfigChanged(const QString &key, const QVariant &value);
    /**
     * @brief The settings were reset, sessions should apply Cutter's rizin defaults and @ref applyTo()
     */
    void rizinSettingsReset();
    void functionsWidgetLayoutChanged(const QString &layout);
    void consoleWrapChanged(bool enabled);
    void navBarLegendChanged(bool enabled);
    void showRawStringsChanged(bool enabled);
#ifdef CUTTER_ENABLE_KSYNTAXHIGHLIGHTING
    void kSyntaxHighlightingThemeChanged();
#endif
};

#endif // CONFIGURATION_H
