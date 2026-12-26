// SPDX-License-Identifier: GPL-2.0-or-later
#include "updaterkcm.h"

#include <KConfigGroup>
#include <KPluginFactory>

#include <QQmlEngine>
#include <QStandardPaths>

#include <updaterdata.h>

using namespace Qt::StringLiterals;

K_PLUGIN_FACTORY_WITH_JSON(UpdaterKcmFactory, "kcm_upsy.json", registerPlugin<UpdaterKcm>(); registerPlugin<UpdaterData>();)

UpdaterKcm::UpdaterKcm(QObject *parent, const KPluginMetaData &data)
    : KQuickManagedConfigModule(parent, data)
    , m_data(new UpdaterData(this))
    // Discover's settings are only read, to warn when both programs would update.
    , m_discover(KSharedConfig::openConfig(u"PlasmaDiscoverUpdates"_s))
    , m_discoverWatcher(KConfigWatcher::create(m_discover))
{
    qmlRegisterUncreatableType<UpdaterSettings>("org.upsy.kcm", 1, 0, "UpdaterSettings", u"Provided as 'kcm.settings'"_s);
    connect(m_discoverWatcher.data(), &KConfigWatcher::configChanged, this, &UpdaterKcm::discoverChanged);
    connect(&m_system, &AbilitiesReader::finished, this, &UpdaterKcm::abilitiesChanged);
    m_system.read();
}

UpdaterSettings *UpdaterKcm::settings() const
{
    return m_data->settings();
}

QString UpdaterKcm::programName() const
{
    return QStringLiteral(UPDATER_NAME);
}

bool UpdaterKcm::canInstallDuringRestart() const
{
    return m_system.abilities().installDuringRestart;
}

bool UpdaterKcm::canRestartOnce() const
{
    return m_system.abilities().singleRestart;
}

static bool hasDiscover()
{
    return !QStandardPaths::findExecutable(u"plasma-discover"_s).isEmpty();
}

bool UpdaterKcm::discoverInstalls() const
{
    return hasDiscover() && m_discover->group(u"Global"_s).readEntry("UseUnattendedUpdates", false);
}

bool UpdaterKcm::discoverNotifies() const
{
    // Discover stores "Never" as -1.
    return hasDiscover() && m_discover->group(u"Global"_s).readEntry("RequiredNotificationInterval", 60 * 60 * 24) >= 0;
}

#include "moc_updaterkcm.cpp"
#include "updaterkcm.moc"
