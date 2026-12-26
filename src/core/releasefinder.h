// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatememory.h"

#include <QDateTime>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <optional>

/// A version of the whole distribution, such as Fedora Linux 46.
struct SystemRelease {
    QString version;
    QString details = {}; // web page about it; may be empty
    bool stable = true;
    QDateTime released = {}; // may be invalid: unknown
    QDateTime endOfLife = {}; // the same

    bool operator==(const SystemRelease &) const = default;
};

/**
 * Looks for newer versions of the distribution, about once a day. Never changes
 * anything, and does not need PackageKit.
 *
 * Distributions describe themselves in an AppStream file, whose list of releases
 * grows with an ordinary update. Some are late with that, so the build can name
 * a web address to ask as well.
 */
class ReleaseFinder : public QObject
{
    Q_OBJECT
public:
    /// What is running now, normally from /etc/os-release.
    struct System {
        QString name;
        QString version;
        QString homepage;
        QString metainfo; // the AppStream file; empty if there is none

        static System current();
    };

    /// The memory is not owned. `address` may be empty.
    ReleaseFinder(const System &system, const QUrl &address, UpdateMemory *memory, QObject *parent = nullptr);

    /// Starts or stops the regular checks. Without them, next() finds nothing.
    void setEnabled(bool enabled);
    /// Looks now, even if it is not time yet.
    void look();

    System system() const;
    /// The version to upgrade to, if there is one.
    std::optional<SystemRelease> next() const;
    /// Where to read about it; may be empty.
    QString detailsUrl() const;

    // The parts, for the tests.
    static QList<SystemRelease> fromMetainfo(const QString &file);
    /// `data` is an AppStream file, or the list of Fedora's releases in JSON, in which `systemName` is looked for.
    static QList<SystemRelease> fromDownload(const QByteArray &data, const QString &systemName);
    /// Versions are upgraded to one after the other, so this is the oldest one that is newer.
    static std::optional<SystemRelease> choose(const QList<SystemRelease> &releases, const QString &currentVersion, const QDateTime &now);

Q_SIGNALS:
    void changed();

private:
    void lookIfDue();
    void finish(const QList<SystemRelease> &downloaded, bool complete);

    const System m_system;
    const QUrl m_address;
    UpdateMemory *const m_memory;
    QNetworkAccessManager m_network;
    QTimer m_timer;
    std::optional<SystemRelease> m_next;
    bool m_enabled = false;
    bool m_looking = false;
};
