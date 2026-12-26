// SPDX-License-Identifier: GPL-2.0-or-later
#include "updatememory.h"

#include <QStandardPaths>

using namespace Qt::StringLiterals;

UpdateMemory::UpdateMemory(const QString &fileName)
    : m_store(fileName.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/upsystaterc"_L1 : fileName,
              QSettings::IniFormat)
{
    // Before version 0.6, DNF5 prepared the offline updates. PackageKit does not
    // know about those, so there is nothing left to remember.
    if (m_store.value("packageManager"_L1).toString() != "PackageKit"_L1) {
        m_store.remove("stagedFingerprint"_L1);
        m_store.remove("scheduledInBoot"_L1);
        m_store.setValue("packageManager"_L1, u"PackageKit"_s);
    }
}

void UpdateMemory::clear()
{
    m_store.clear();
    m_store.setValue("packageManager"_L1, u"PackageKit"_s);
}

QDateTime UpdateMemory::lastChecked() const
{
    return m_store.value("lastChecked"_L1).toDateTime();
}

void UpdateMemory::setLastChecked(const QDateTime &when)
{
    m_store.setValue("lastChecked"_L1, when);
}

QDateTime UpdateMemory::pausedUntil() const
{
    return m_store.value("pausedUntil"_L1).toDateTime();
}

void UpdateMemory::setPausedUntil(const QDateTime &when)
{
    m_store.setValue("pausedUntil"_L1, when);
}

QString UpdateMemory::stagedFingerprint() const
{
    return m_store.value("stagedFingerprint"_L1).toString();
}

void UpdateMemory::setStagedFingerprint(const QString &fingerprint)
{
    m_store.setValue("stagedFingerprint"_L1, fingerprint);
}

QList<PendingUpdate> UpdateMemory::stagedUpdates() const
{
    QList<PendingUpdate> updates;
    const QStringList lines = m_store.value("stagedUpdates"_L1).toStringList();
    for (const QString &line : lines) {
        const QStringList parts = line.split(u' ');
        if (parts.size() == 4) {
            updates.append({.name = parts[0], .version = parts[1], .arch = parts[2], .repository = {}, .action = parts[3]});
        }
    }
    return updates;
}

void UpdateMemory::setStagedUpdates(const QList<PendingUpdate> &updates)
{
    QStringList lines;
    for (const PendingUpdate &update : updates) {
        lines.append(QStringList{update.name, update.version, update.arch, update.action}.join(u' '));
    }
    m_store.setValue("stagedUpdates"_L1, lines);
}

QString UpdateMemory::failureReport() const
{
    return m_store.value("failureReport"_L1).toString();
}

void UpdateMemory::setFailureReport(const QString &value)
{
    if (value.isEmpty()) {
        m_store.remove("failureReport"_L1);
    } else {
        m_store.setValue("failureReport"_L1, value);
    }
}

QString UpdateMemory::scheduledInBoot() const
{
    return m_store.value("scheduledInBoot"_L1).toString();
}

void UpdateMemory::setScheduledInBoot(const QString &bootId)
{
    m_store.setValue("scheduledInBoot"_L1, bootId);
}

bool UpdateMemory::mayReschedule() const
{
    return m_store.value("mayReschedule"_L1).toBool();
}

void UpdateMemory::setMayReschedule(bool value)
{
    m_store.setValue("mayReschedule"_L1, value);
}

QString UpdateMemory::skippedInBoot() const
{
    return m_store.value("skippedInBoot"_L1).toString();
}

void UpdateMemory::setSkippedInBoot(const QString &value)
{
    m_store.setValue("skippedInBoot"_L1, value);
}

QString UpdateMemory::failedFingerprint() const
{
    return m_store.value("failedFingerprint"_L1).toString();
}

void UpdateMemory::setFailedFingerprint(const QString &value)
{
    m_store.setValue("failedFingerprint"_L1, value);
}

QDateTime UpdateMemory::securityChecked() const
{
    return m_store.value("securityChecked"_L1).toDateTime();
}

void UpdateMemory::setSecurityChecked(const QDateTime &value)
{
    m_store.setValue("securityChecked"_L1, value);
}

bool UpdateMemory::securityOnly() const
{
    return m_store.value("securityOnly"_L1).toBool();
}

void UpdateMemory::setSecurityOnly(bool value)
{
    m_store.setValue("securityOnly"_L1, value);
}

QString UpdateMemory::restartNeededInBoot() const
{
    return m_store.value("restartNeededInBoot"_L1).toString();
}

void UpdateMemory::setRestartNeededInBoot(const QString &value)
{
    m_store.setValue("restartNeededInBoot"_L1, value);
}

QString UpdateMemory::logOutNeededInSession() const
{
    return m_store.value("logOutNeededInSession"_L1).toString();
}

void UpdateMemory::setLogOutNeededInSession(const QString &value)
{
    m_store.setValue("logOutNeededInSession"_L1, value);
}

QString UpdateMemory::upgradeInBoot() const
{
    return m_store.value("upgradeInBoot"_L1).toString();
}

QString UpdateMemory::upgradeVersion() const
{
    return m_store.value("upgradeVersion"_L1).toString();
}

void UpdateMemory::setUpgrade(const QString &bootId, const QString &version)
{
    m_store.setValue("upgradeInBoot"_L1, bootId);
    m_store.setValue("upgradeVersion"_L1, version);
}

QDateTime UpdateMemory::releasesChecked() const
{
    return m_store.value("releasesChecked"_L1).toDateTime();
}

void UpdateMemory::setReleasesChecked(const QDateTime &value)
{
    m_store.setValue("releasesChecked"_L1, value);
}

QString UpdateMemory::nextRelease() const
{
    return m_store.value("nextRelease"_L1).toString();
}

void UpdateMemory::setNextRelease(const QString &value)
{
    m_store.setValue("nextRelease"_L1, value);
}

QString UpdateMemory::nextReleaseDetails() const
{
    return m_store.value("nextReleaseDetails"_L1).toString();
}

void UpdateMemory::setNextReleaseDetails(const QString &value)
{
    m_store.setValue("nextReleaseDetails"_L1, value);
}

QString UpdateMemory::announcedRelease() const
{
    return m_store.value("announcedRelease"_L1).toString();
}

void UpdateMemory::setAnnouncedRelease(const QString &value)
{
    m_store.setValue("announcedRelease"_L1, value);
}

QDateTime UpdateMemory::waitingSince() const
{
    return m_store.value("waitingSince"_L1).toDateTime();
}

void UpdateMemory::setWaitingSince(const QDateTime &value)
{
    m_store.setValue("waitingSince"_L1, value);
}

QDateTime UpdateMemory::lastReminder() const
{
    return m_store.value("lastReminder"_L1).toDateTime();
}

void UpdateMemory::setLastReminder(const QDateTime &value)
{
    m_store.setValue("lastReminder"_L1, value);
}

QDateTime UpdateMemory::snoozedUntil() const
{
    return m_store.value("snoozedUntil"_L1).toDateTime();
}

void UpdateMemory::setSnoozedUntil(const QDateTime &value)
{
    m_store.setValue("snoozedUntil"_L1, value);
}

int UpdateMemory::snoozesUsed() const
{
    return m_store.value("snoozesUsed"_L1).toInt();
}

void UpdateMemory::setSnoozesUsed(int value)
{
    m_store.setValue("snoozesUsed"_L1, value);
}
