// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <KConfigWatcher>
#include <KQuickManagedConfigModule>

#include <updatersettings.h>

#include "systemabilities.h"

class UpdaterData;

class UpdaterKcm : public KQuickManagedConfigModule
{
    Q_OBJECT
    Q_PROPERTY(UpdaterSettings *settings READ settings CONSTANT)
    Q_PROPERTY(bool discoverInstalls READ discoverInstalls NOTIFY discoverChanged)
    Q_PROPERTY(bool discoverNotifies READ discoverNotifies NOTIFY discoverChanged)
    /// What works on this system. True until that is known, except for the last.
    Q_PROPERTY(bool canInstallDuringRestart READ canInstallDuringRestart NOTIFY abilitiesChanged)
    Q_PROPERTY(bool canBeSmart READ canBeSmart NOTIFY abilitiesChanged)
    Q_PROPERTY(bool canRestartOnce READ canRestartOnce NOTIFY abilitiesChanged)
public:
    UpdaterKcm(QObject *parent, const KPluginMetaData &data);

    UpdaterSettings *settings() const;
    /// Whether Discover updates the system by itself.
    bool discoverInstalls() const;
    /// Whether Discover tells the user about updates.
    bool discoverNotifies() const;
    bool canInstallDuringRestart() const;
    bool canBeSmart() const;
    bool canRestartOnce() const;

Q_SIGNALS:
    void abilitiesChanged();
    void discoverChanged();

private:
    UpdaterData *const m_data;
    AbilitiesReader m_system;
    KSharedConfig::Ptr m_discover;
    KConfigWatcher::Ptr m_discoverWatcher;
};
