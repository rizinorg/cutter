#ifndef ANALYSISTASK_H
#define ANALYSISTASK_H

#include "common/AsyncTask.h"
#include "common/InitialOptions.h"
// #include "core/Cutter.h"

class Session;
class MainWindow;
class InitialOptionsDialog;

/**
 * @brief Background task for initial binary analysis and file loading
 */
class AnalysisTask : public AsyncTask
{
    Q_OBJECT

public:
    explicit AnalysisTask(Session *session);
    ~AnalysisTask();

    QString getTitle() const override;

    void setOptions(const InitialOptions &options) { this->options = options; }

    void interrupt() override;

    bool getOpenFileFailed() const { return openFailed; }

protected:
    void runTask() override;

signals:
    void openFileFailed(const QString &message);

private:
    Session *const session;
    InitialOptions options;

    bool openFailed = false;
};

#endif // ANALYSISTASK_H
