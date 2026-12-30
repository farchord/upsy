// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatebackend.h"

#include <QDateTime>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <optional>

/// What UpdateController has to remember between sessions. Not meant to be
/// edited; the user's choices are in UpdateOptions.
class UpdateMemory
{
public:
    /// An empty file name uses the user's normal state directory.
    explicit UpdateMemory(const QString &fileName = {});

    void clear();

    QDateTime lastChecked() const;
    void setLastChecked(const QDateTime &when);
    /// Boot in which that was.
    QString checkedInBoot() const;
    void setCheckedInBoot(const QString &value);
    QDateTime pausedUntil() const;
    void setPausedUntil(const QDateTime &when);
    /// Identifies the set of updates that was staged last.
    QString stagedFingerprint() const;
    void setStagedFingerprint(const QString &fingerprint);
    /// The updates that were staged last. Only what is needed to recognize them.
    QList<PendingUpdate> stagedUpdates() const;
    void setStagedUpdates(const QList<PendingUpdate> &updates);
    /// What the last real check found, in any form that tells updates apart.
    /// Nothing if no check has remembered it yet.
    std::optional<QStringList> knownUpdates() const;
    void setKnownUpdates(const QStringList &updates);
    /// All about the last install that failed, until one succeeds.
    QString failureReport() const;
    void setFailureReport(const QString &value);
    /// Boot in which an offline install was scheduled; empty if none was.
    QString scheduledInBoot() const;
    void setScheduledInBoot(const QString &bootId);
    /// Whether what is scheduled is ours, and may be replaced or cancelled to follow the options.
    bool mayReschedule() const;
    void setMayReschedule(bool value);
    /// Boot whose end should not install anything, because the user said so.
    QString skippedInBoot() const;
    void setSkippedInBoot(const QString &value);
    /// Identifies the updates whose offline install failed.
    QString failedFingerprint() const;
    void setFailedFingerprint(const QString &value);
    /// Boot in which an upgrade of the system was scheduled, and to which version; empty if none was.
    QString upgradeInBoot() const;
    QString upgradeVersion() const;
    void setUpgrade(const QString &bootId, const QString &version);
    /// Used by ReleaseFinder.
    QDateTime releasesChecked() const;
    void setReleasesChecked(const QDateTime &value);
    QString nextRelease() const;
    void setNextRelease(const QString &value);
    QString nextReleaseDetails() const;
    void setNextReleaseDetails(const QString &value);
    /// The version that the user was told about last.
    QString announcedRelease() const;
    void setAnnouncedRelease(const QString &value);
    /// Used by RestartPolicy.
    QDateTime readySince() const;
    void setReadySince(const QDateTime &value);
    /// Returns whether `what` was not yet announced since the last check, and remembers that it is now.
    bool rememberAnnounced(const QString &what);
    QDateTime snoozedUntil() const;
    void setSnoozedUntil(const QDateTime &value);
    int snoozesUsed() const;
    void setSnoozesUsed(int value);

private:
    QSettings m_store;
};
