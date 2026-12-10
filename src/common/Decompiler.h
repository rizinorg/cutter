#ifndef DECOMPILER_H
#define DECOMPILER_H

#include "CutterCommon.h"

#include <QObject>
#include <QString>

#include <rz_util/rz_annotated_code.h>

class Session;

/**
 * @brief Implements a decompiler that can be registered using
 * CutterApplication::registerDecompiler()
 */
class CUTTER_EXPORT Decompiler : public QObject
{
    Q_OBJECT

private:
    const QString id;
    const QString name;

public:
    Decompiler(const QString &id, const QString &name, QObject *parent = nullptr);
    virtual ~Decompiler() = default;

    static RzAnnotatedCode *makeWarning(const QString &warningMessage);

    QString getId() const { return id; }
    QString getName() const { return name; }
    virtual bool isRunning() { return false; }
    virtual bool isCancelable() { return false; }

    /**
     * @brief Decompile the function at @p addr and emit finished() with the result
     * @param session The session to decompile in
     */
    virtual void decompileAt(Session *session, RVA addr) = 0;
    virtual void cancel() {}

signals:
    void finished(RzAnnotatedCode *codeDecompiled);
};

#endif // DECOMPILER_H
