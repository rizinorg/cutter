#pragma once

#include "core/sessions/Session.h"

class Session;

class MainWindow;

/**
 * @brief Class to synchronize seeks with other widgets
 */
class CUTTER_EXPORT CutterSeekable : public QObject
{
    Q_OBJECT

public:
    explicit CutterSeekable(Session *session, QObject *parent = nullptr);
    ~CutterSeekable();

    /**
     * @brief seek changes current offset.
     * If the seekable is synchronized with Core, then
     * the Core offset will be modified and then the RizinWrapper::seekChanged
     * signal will be emitted.
     * In any case, CutterSeekable::seekableSeekChanged is emitted.
     * @param addr the location to seek at.
     * @param type the type of seek wrt history (Undo, Redo, or New)
     */
    void seek(RVA addr, RizinWrapper::SeekHistoryType type = RizinWrapper::SeekHistoryType::New)
    {
        updateSeek(addr, type, false);
    }

    /**
     * @brief setSynchronization sets
     * Core seek synchronization.
     */
    void setSynchronization(bool sync);

    /**
     * @brief getOffset returns the seekable offset.
     * If the seekable is synchronized with Core, this function
     * is similar to the session's getOffset().
     * If it's not synchronized, it will return the seekable current seek.
     * @return the seekable current offset.
     */
    RVA getOffset() const;

    /**
     * @brief isSynchronized tells whether the seekable
     * is synchronized with Core or not.
     * @return true if synchronized, false otherwise
     */
    bool isSynchronized() const;

    /**
     * @brief seekToReference will seek to the function or the object which is referenced in a given
     * offset
     * @param offset An address that contains a reference to jump to
     */
    void seekToReference(RVA offset);

public slots:
    /**
     * @brief seekPrev seeks to last location.
     */
    void seekPrev();

    /**
     * @brief toggleSyncWithCore toggles Core seek synchronization.
     */
    void toggleSynchronization();

private slots:
    void onCoreSeekChanged(RVA addr, RizinWrapper::SeekHistoryType type);

private:
    Session *session;

    /**
     * @brief widgetOffset widget seek location.
     */
    RVA widgetOffset = RVA_INVALID;

    /**
     * @brief previousOffset last seek location.
     * @todo maybe use an actual history?
     */
    RVA previousOffset = RVA_INVALID;

    /**
     * @brief synchronized tells with the seekable's offset is
     * synchronized with core or not.
     */
    bool synchronized = true;

    /**
     * @brief internal method for changing the seek
     * @param localOnly whether the seek should be updated globally if synchronized
     */
    void updateSeek(RVA addr, RizinWrapper::SeekHistoryType type, bool localOnly);

signals:
    void seekableSeekChanged(RVA addr, RizinWrapper::SeekHistoryType type);
    void syncChanged();
};
