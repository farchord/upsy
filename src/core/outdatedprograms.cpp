// SPDX-License-Identifier: GPL-2.0-or-later
#include "outdatedprograms.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace
{
QByteArray contents(const QString &fileName)
{
    QFile file(fileName);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/// Plasma and GNOME start each program in a systemd unit that is named after its
/// desktop file: app-org.kde.dolphin-1234.scope or app-org.kde.dolphin@1a2b.service.
QString desktopName(const QByteArray &cgroup)
{
    static const QRegularExpression pattern(u"/app-(?:(?:gnome|dbus|flatpak|KDE)-)?([^/@]+?)(?:@([^/]*)\\.service|-[0-9a-f]+\\.scope)(?:/|\\s|$)"_s);
    const auto match = pattern.match(QString::fromUtf8(cgroup));
    if (!match.hasMatch() || match.captured(2) == "autostart"_L1) {
        return {};
    }
    // systemd writes "-" within the name as "\x2d"
    return match.captured(1).replace("\\x2d"_L1, "-"_L1);
}

/// Whether the process has code mapped that is no longer on the disk.
bool usesReplacedCode(const QByteArray &maps)
{
    const QList<QByteArray> lines = maps.split('\n');
    for (const QByteArray &line : lines) {
        // address permissions offset device inode path
        if (!line.endsWith(" (deleted)")) {
            continue;
        }
        const qsizetype path = line.indexOf('/');
        const QByteArray permissions = line.mid(line.indexOf(' ') + 1, 4);
        if (path > 0 && permissions.contains('x') && (line.mid(path, 5) == "/usr/" || line.mid(path, 5) == "/opt/")) {
            return true;
        }
    }
    return false;
}
}

QStringList OutdatedPrograms::find(const QString &proc)
{
    QStringList names;
    const QStringList processes = QDir(proc).entryList({u"[0-9]*"_s}, QDir::Dirs);
    for (const QString &process : processes) {
        const QString directory = proc + u'/' + process;
        const QString name = desktopName(contents(directory + "/cgroup"_L1));
        // Those of other users cannot be read, which leaves them out.
        if (!name.isEmpty() && !names.contains(name) && usesReplacedCode(contents(directory + "/maps"_L1))) {
            names.append(name);
        }
    }
    names.sort();
    return names;
}
