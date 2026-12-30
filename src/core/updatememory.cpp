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

QString UpdateMemory::checkedInBoot() const
{
    return m_store.value("checkedInBoot"_L1).toString();
}

void UpdateMemory::setCheckedInBoot(const QString &value)
{
    m_store.setValue("checkedInBoot"_L1, value);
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
        if (parts.size() >= 4) {
            updates.append({.name = parts[0],
                            .version = parts[1],
                            .arch = parts[2],
                            .repository = {},
                            .action = parts[3],
                            .security = parts.value(4) == "security"_L1});
        }
    }
    return updates;
}

void UpdateMemory::setStagedUpdates(const QList<PendingUpdate> &updates)
{
    QStringList lines;
    for (const PendingUpdate &update : updates) {
        QStringList parts{update.name, update.version, update.arch, update.action};
        if (update.security) {
            parts.append(u"security"_s);
        }
        lines.append(parts.join(u' '));
    }
    m_store.setValue("stagedUpdates"_L1, lines);
}

std::optional<QStringList> UpdateMemory::knownUpdates() const
{
    if (!m_store.contains("knownUpdates"_L1)) {
        return {};
    }
    return m_store.value("knownUpdates"_L1).toStringList();
}

void UpdateMemory::setKnownUpdates(const QStringList &updates)
{
    m_store.setValue("knownUpdates"_L1, updates);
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

QDateTime UpdateMemory::readySince() const
{
    return m_store.value("readySince"_L1).toDateTime();
}

void UpdateMemory::setReadySince(const QDateTime &value)
{
    m_store.setValue("readySince"_L1, value);
}

bool UpdateMemory::rememberAnnounced(const QString &what)
{
    QStringList announced;
    if (m_store.contains("announcedForCheck"_L1) && m_store.value("announcedForCheck"_L1).toDateTime() == lastChecked()) {
        announced = m_store.value("announced"_L1).toStringList();
    }
    if (announced.contains(what)) {
        return false;
    }
    announced.append(what);
    m_store.setValue("announcedForCheck"_L1, lastChecked());
    m_store.setValue("announced"_L1, announced);
    return true;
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
