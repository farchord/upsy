// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatebackend.h"

#include <QDateTime>
#include <QSettings>
#include <QString>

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
    QDateTime pausedUntil() const;
    void setPausedUntil(const QDateTime &when);
    /// Identifies the set of updates that was staged last.
    QString stagedFingerprint() const;
    void setStagedFingerprint(const QString &fingerprint);
    /// The updates that were staged last. Only what is needed to recognize them.
    QList<PendingUpdate> stagedUpdates() const;
    void setStagedUpdates(const QList<PendingUpdate> &updates);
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
    /// Like lastChecked, but also counts checks for security updates alone.
    QDateTime securityChecked() const;
    void setSecurityChecked(const QDateTime &value);
    /// Whether the last check looked for security updates alone.
    bool securityOnly() const;
    void setSecurityOnly(bool value);
    /// Boot in which something was installed that needs a restart.
    QString restartNeededInBoot() const;
    void setRestartNeededInBoot(const QString &value);
    /// Login session in which something was installed that needs a new login.
    QString logOutNeededInSession() const;
    void setLogOutNeededInSession(const QString &value);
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
    QDateTime waitingSince() const;
    void setWaitingSince(const QDateTime &value);
    QDateTime lastReminder() const;
    void setLastReminder(const QDateTime &value);
    QDateTime snoozedUntil() const;
    void setSnoozedUntil(const QDateTime &value);
    int snoozesUsed() const;
    void setSnoozesUsed(int value);

private:
    QSettings m_store;
};
