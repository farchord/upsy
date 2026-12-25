// SPDX-License-Identifier: GPL-2.0-or-later
#include "restartpackages.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <optional>

using namespace Qt::StringLiterals;

namespace
{
// Packagers forget the advisories' restart flags, and not every repository has
// advisories. So these lists are rather too long than too short.

/// In use until the computer restarts.
const QStringList s_system{
    // DNF5's own list
    u"kernel*"_s, u"linux-firmware*"_s, u"microcode_ctl"_s, u"dbus*"_s, u"glibc*"_s, u"systemd*"_s, u"gnutls"_s, u"openssl-libs"_s,
    // Starting up, storage and logging in
    u"*-firmware"_s, u"grub2*"_s, u"shim*"_s, u"dracut*"_s, u"cryptsetup*"_s, u"device-mapper*"_s, u"lvm2*"_s, u"selinux-policy*"_s,
    u"libselinux"_s, u"polkit*"_s, u"pam"_s, u"pam-libs"_s, u"sddm*"_s, u"plasma-login*"_s, u"util-linux*"_s, u"filesystem"_s, u"fedora-release*"_s,
    // Graphics drivers with a part in the kernel
    u"*nvidia*"_s,
};

/// In use until the user logs out.
const QStringList s_session{
    // Graphics
    u"mesa-*"_s, u"libdrm"_s, u"libglvnd*"_s, u"xorg-x11-drv-*"_s, u"xorg-x11-server-*"_s, u"libwayland-*"_s, u"libinput"_s,
    // The desktop. Its parts load more of themselves while running, and versions must match.
    u"qt6-*"_s, u"kf6-*"_s, u"plasma-*"_s, u"libplasma*"_s, u"kwin*"_s, u"kscreenlocker*"_s, u"layer-shell-qt*"_s, u"pipewire*"_s, u"wireplumber*"_s,
};

/// The package manager itself. Better not replaced while it works, but fine afterwards.
const QStringList s_packageManager{
    u"rpm"_s, u"rpm-libs"_s, u"dnf5*"_s, u"libdnf5*"_s, u"libsolv"_s, u"PackageKit"_s, u"PackageKit-glib"_s, u"PackageKit-backend-*"_s,
};

bool isListed(const QString &name, const QStringList &patterns)
{
    return std::ranges::any_of(patterns, [&name](const QString &pattern) {
        const auto expression = QRegularExpression::fromWildcard(pattern.trimmed(), Qt::CaseInsensitive);
        return !pattern.trimmed().isEmpty() && (!expression.isValid() || expression.match(name).hasMatch());
    });
}

/// Names from DNF5's configuration. Nothing if a file cannot be read.
std::optional<QStringList> dropIns(const QStringList &directories)
{
    QStringList names;
    QSet<QString> seen; // a file hides those of the same name in later directories
    for (const QString &directory : directories) {
        const QFileInfoList files = QDir(directory).entryInfoList({u"*.conf"_s}, QDir::Files);
        for (const QFileInfo &info : files) {
            if (seen.contains(info.fileName())) {
                continue;
            }
            seen.insert(info.fileName());
            QFile file(info.filePath());
            if (!file.open(QIODevice::ReadOnly)) {
                return {};
            }
            const QStringList lines = QString::fromUtf8(file.readAll()).split(u'\n');
            for (const QString &line : lines) {
                const QString name = line.trimmed();
                if (!name.isEmpty() && !name.startsWith(u'#')) {
                    names.append(name);
                }
            }
        }
    }
    return names;
}
}

QStringList RestartPackages::dropInDirectories()
{
    return {u"/etc/dnf/suggest-reboot.d"_s, u"/usr/share/dnf5/suggest-reboot.d"_s};
}

QString RestartPackages::firstMatch(const QList<PendingUpdate> &updates, const QStringList &extraPatterns, const QStringList &directories)
{
    if (updates.isEmpty()) {
        return {};
    }
    const auto configured = dropIns(directories);
    if (!configured) {
        return updates.first().name;
    }
    const QStringList patterns = s_system + s_session + s_packageManager + *configured + extraPatterns;
    for (const PendingUpdate &update : updates) {
        // Anything but these can take something away from running programs.
        const bool ordinary = update.action == "Upgrade"_L1 || update.action == "Install"_L1;
        if (!ordinary || update.restart == PendingUpdate::Restart::System || update.name.isEmpty() || isListed(update.name, patterns)) {
            return update.name.isEmpty() ? u"?"_s : update.name;
        }
    }
    return {};
}

PendingUpdate::Restart RestartPackages::neededAfter(const QList<PendingUpdate> &updates, const QStringList &extraPatterns, const QStringList &directories)
{
    const auto configured = dropIns(directories);
    if (!configured && !updates.isEmpty()) {
        return PendingUpdate::Restart::System; // better one restart too many
    }
    const QStringList system = s_system + configured.value_or(QStringList()) + extraPatterns;
    auto need = PendingUpdate::Restart::Unknown;
    for (const PendingUpdate &update : updates) {
        need = std::max(need, update.restart);
        if (isListed(update.name, system)) {
            need = PendingUpdate::Restart::System;
        } else if (isListed(update.name, s_session)) {
            need = std::max(need, PendingUpdate::Restart::Session);
        }
    }
    return need;
}
