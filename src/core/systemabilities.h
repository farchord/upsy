// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updateoptions.h"

#include <QObject>
#include <QString>

/**
 * What this computer lets Upsy do. That depends on the distribution, and is only
 * known while running: PackageKit has a backend for each package manager, and
 * the packages may run on another version of systemd than they were built with.
 */
struct SystemAbilities {
    /// Why nothing works at all; None if it does.
    enum Problem { None, ImageBased, UnknownBackend, NoUpdates };

    Problem problem = None;
    QString backend; // PackageKit's name for the package manager
    bool refresh = true; // has metadata to refresh
    bool restartFlags = true; // says which updates need a restart or a new login
    bool updateDetails = true;
    bool descriptions = true;
    bool installedVersions = true;
    bool installDuringRestart = true;
    bool singleRestart = false;
    bool systemUpgrade = false; // to a new version of the distribution
    bool upgradeNeedsSimulation = false; // or else it works with old metadata

    /// Whether the Smart mode has enough to go by.
    bool smart() const
    {
        return installDuringRestart && restartFlags;
    }

    /// The options without what does not work here.
    UpdateOptions limited(UpdateOptions options) const;

    /// `roles` as in PackageKit's property, `offlineService` whether its service for offline updates is installed.
    static SystemAbilities judge(const QString &backend, qulonglong roles, bool offlineService, bool imageBased, const QString &systemdVersion);

    /// "261.3-1.fc45" and "v261" are both 261. 0 if unknown.
    static int majorVersion(const QString &version);

    bool operator==(const SystemAbilities &) const = default;
};

/// Asks PackageKit and systemd. Until they have answered, everything is thought to work.
class AbilitiesReader : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    void read();
    SystemAbilities abilities() const;

Q_SIGNALS:
    void finished(const SystemAbilities &abilities);

private:
    SystemAbilities m_abilities;
};
