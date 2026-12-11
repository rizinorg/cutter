#include "CutterSeekable.h"

#include "core/MainWindow.h"

#include <QPlainTextEdit>

CutterSeekable::CutterSeekable(Session *session, QObject *parent)
    : QObject(parent), session(session)
{
    session->connect(&RizinWrapper::seekChanged, this, &CutterSeekable::onCoreSeekChanged);
}

CutterSeekable::~CutterSeekable() {}

void CutterSeekable::setSynchronization(bool sync)
{
    synchronized = sync;
    onCoreSeekChanged(LOCK(session, { return rizin->getOffset(); }),
                      RizinWrapper::SeekHistoryType::New);
    emit syncChanged();
}

void CutterSeekable::onCoreSeekChanged(RVA addr, RizinWrapper::SeekHistoryType type)
{
    if (synchronized && widgetOffset != addr) {
        updateSeek(addr, type, true);
    }
}

void CutterSeekable::updateSeek(RVA addr, RizinWrapper::SeekHistoryType type, bool localOnly)
{
    previousOffset = widgetOffset;
    widgetOffset = addr;
    if (synchronized && !localOnly) {
        LOCK(session, { rizin->seek(addr); });
    }

    emit seekableSeekChanged(addr, type);
}

void CutterSeekable::seekPrev()
{
    if (synchronized) {
        LOCK(session, { rizin->seekPrev(); });
    } else {
        this->seek(previousOffset, RizinWrapper::SeekHistoryType::Undo);
    }
}

RVA CutterSeekable::getOffset() const
{
    return (synchronized) ? LOCK(session, { return rizin->getOffset(); }) : widgetOffset;
}

void CutterSeekable::toggleSynchronization()
{
    setSynchronization(!synchronized);
}

bool CutterSeekable::isSynchronized() const
{
    return synchronized;
}

void CutterSeekable::seekToReference(RVA offset)
{
    if (offset == RVA_INVALID) {
        return;
    }

    const QList<XrefDescription> refs =
            LOCK(session, { return rizin->getXRefs(offset, false, false); });

    if (refs.length()) {
        if (refs.length() > 1) {
            qWarning() << tr("More than one (%1) references here. Weird behaviour expected.")
                                  .arg(refs.length());
        }
        // Try first call
        for (auto &ref : refs) {
            if (ref.to != RVA_INVALID && ref.type == "CALL") {
                session->seekAndShow(ref.to);
                return;
            }
        }
        // Fallback to first valid, if any
        for (auto &ref : refs) {
            if (ref.to != RVA_INVALID) {
                session->seekAndShow(ref.to);
                return;
            }
        }
    }
}
