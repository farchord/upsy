// SPDX-License-Identifier: GPL-2.0-or-later
#include "systemabilities.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QRegularExpression>
#include <QVariantMap>

#include <algorithm>
#include <iterator>

using namespace Qt::StringLiterals;

namespace
{
// PackageKit lists the operations that a backend has ("roles"), but not whether
// it fills in the restart flags, nor whether it respects the flags for only
// simulating and only downloading. One that does not would install at once
// what should only be looked at. So only backends whose source was checked
// (PackageKit 1.4.1) are used. "nix" ignores both flags.
struct Backend {
    QLatin1StringView name;
    bool restartFlags;
    // Whether it can upgrade the whole system during a restart.
    enum { No, Yes, AfterSimulation } upgrade = No;
};
constexpr Backend KnownBackends[]{
    {"dnf5"_L1, true, Backend::Yes}, // from the advisories: restart, new login, programs
    {"zypp"_L1, true, Backend::AfterSimulation}, // the same, from the patches; only a simulation refreshes the new repositories
    {"apt"_L1, false}, // only for a handful of packages, nothing about the desktop
    {"alpm"_L1, false}, // only for packages called "kernel*", which Arch Linux does not have
    {"dummy"_L1, true, Backend::Yes}, // PackageKit's own, for tests
    {"eopkg"_L1, false},
    {"freebsd"_L1, false},
    {"portage"_L1, false},
};

// The numbers are part of PackageKit's D-Bus interface.
enum Role { GetDetails = 3, GetUpdateDetail = 8, GetUpdates = 9, RefreshCache = 13, Resolve = 17, UpdatePackages = 22, UpgradeSystem = 33 };

constexpr int FirstWithSoftReboot = 254;

bool offlineServiceExists()
{
    // systemd starts it through this link during an offline update.
    const QString link = u"/systemd/system/system-update.target.wants/packagekit-offline-update.service"_s;
    return QFile::exists(u"/run/systemd/system"_s)
        && (QFile::exists("/usr/lib"_L1 + link) || QFile::exists("/lib"_L1 + link) || QFile::exists(u"/etc/systemd/system/system-update.target.wants/packagekit-offline-update.service"_s));
}
}

int SystemAbilities::majorVersion(const QString &version)
{
    static const QRegularExpression number(u"^v?(\\d+)"_s);
    return number.match(version).captured(1).toInt();
}

SystemAbilities SystemAbilities::judge(const QString &backend, qulonglong roles, bool offlineService, bool imageBased, const QString &systemdVersion)
{
    auto has = [roles](Role role) {
        return ((roles >> role) & 1) != 0;
    };
    const auto known = std::ranges::find(KnownBackends, backend, &Backend::name);

    SystemAbilities result;
    result.backend = backend;
    if (imageBased) {
        result.problem = ImageBased;
    } else if (known == std::end(KnownBackends)) {
        result.problem = UnknownBackend;
    } else if (!has(GetUpdates) || !has(UpdatePackages)) {
        result.problem = NoUpdates;
    }
    result.refresh = has(RefreshCache);
    result.updateDetails = has(GetUpdateDetail);
    result.restartFlags = result.updateDetails && known != std::end(KnownBackends) && known->restartFlags;
    result.descriptions = has(GetDetails);
    result.installedVersions = has(Resolve);
    result.installDuringRestart = offlineService;
    if (known != std::end(KnownBackends) && result.problem == None) {
        result.systemUpgrade = offlineService && has(UpgradeSystem) && known->upgrade != Backend::No;
        result.upgradeNeedsSimulation = known->upgrade == Backend::AfterSimulation;
    }
#ifdef UPDATER_SINGLE_RESTART
    result.singleRestart = offlineService && majorVersion(systemdVersion) >= FirstWithSoftReboot;
#else
    Q_UNUSED(systemdVersion)
    Q_UNUSED(FirstWithSoftReboot)
#endif
    return result;
}

UpdateOptions SystemAbilities::limited(UpdateOptions options) const
{
    if (!installDuringRestart) {
        options.installMode = UpdateOptions::RightAway;
    } else if (options.installMode == UpdateOptions::Smart && !smart()) {
        options.installMode = UpdateOptions::OnRestart; // when in doubt, the safe way
    }
    return options;
}

SystemAbilities AbilitiesReader::abilities() const
{
    return m_abilities;
}

void AbilitiesReader::read()
{
    auto get = [this](const QString &service, const QString &path, const QString &interface, auto done) {
        auto message = QDBusMessage::createMethodCall(service, path, u"org.freedesktop.DBus.Properties"_s, u"GetAll"_s);
        message << interface;
        auto watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done] {
            watcher->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *watcher;
            done(reply.isError() ? QVariantMap() : reply.value());
        });
    };
    get(u"org.freedesktop.systemd1"_s, u"/org/freedesktop/systemd1"_s, u"org.freedesktop.systemd1.Manager"_s, [this, get](const QVariantMap &systemd) {
        const QString version = systemd.value(u"Version"_s).toString();
        get(u"org.freedesktop.PackageKit"_s, u"/org/freedesktop/PackageKit"_s, u"org.freedesktop.PackageKit"_s, [this, version](const QVariantMap &values) {
            // Without an answer, the first real operation will say what is wrong.
            if (!values.isEmpty()) {
                m_abilities = SystemAbilities::judge(values.value(u"BackendName"_s).toString(),
                                                     values.value(u"Roles"_s).toULongLong(),
                                                     offlineServiceExists(),
                                                     QFile::exists(u"/run/ostree-booted"_s),
                                                     version);
            }
            Q_EMIT finished(m_abilities);
        });
    });
}
