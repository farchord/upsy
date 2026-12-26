// SPDX-License-Identifier: GPL-2.0-or-later
#include "releasefinder.h"

#include <AppStreamQt/component.h>
#include <AppStreamQt/metadata.h>
#include <AppStreamQt/release.h>
#include <AppStreamQt/systeminfo.h>
#include <AppStreamQt/utils.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#undef signals // GLib uses this as an ordinary name
#include <appstream.h>

#include <algorithm>
#include <chrono>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace
{
constexpr qint64 LargestDownload = 4 * 1024 * 1024;

/// The version ends up in PackageKit and in commands shown to the user.
bool isVersion(const QString &text)
{
    static const QRegularExpression version(u"^[0-9][0-9.]{0,15}$"_s);
    return version.match(text).hasMatch();
}

bool isWebPage(const QString &address)
{
    return address.startsWith("https://"_L1) && QUrl(address, QUrl::StrictMode).isValid();
}

QList<SystemRelease> releasesOf(AppStream::Component component)
{
    if (component.kind() != AppStream::Component::KindOperatingSystem) {
        return {};
    }
    // The list may be in a file of its own. Never from the network, which this would wait for.
    const auto list = component.loadReleases(false).value_or(component.releasesPlain());
    QList<SystemRelease> result;
    for (const AppStream::Release &release : list.entries()) {
        // AppStreamQt has this only since 1.1.4, but the library below it had it before.
        const QString details = QString::fromUtf8(as_release_get_url(release.cPtr(), AS_RELEASE_URL_KIND_DETAILS));
        result.append({
            .version = release.version(),
            .details = isWebPage(details) ? details : QString(),
            .stable = release.kind() == AppStream::Release::KindStable,
            .released = release.timestamp(),
            .endOfLife = release.timestampEol(),
        });
    }
    return result;
}
}

ReleaseFinder::System ReleaseFinder::System::current()
{
    const AppStream::SystemInfo info;
    System system{.name = info.osName(), .version = info.osVersion(), .homepage = info.osHomepage(), .metainfo = {}};
    if (!isWebPage(system.homepage)) {
        system.homepage.clear();
    }
    const QString file = "/usr/share/metainfo/"_L1 + AppStream::SystemInfo::currentDistroComponentId() + ".metainfo.xml"_L1;
    if (QFile::exists(file)) {
        system.metainfo = file;
    }
    return system;
}

ReleaseFinder::ReleaseFinder(const System &system, const QUrl &address, UpdateMemory *memory, QObject *parent)
    : QObject(parent)
    , m_system(system)
    , m_address(address)
    , m_memory(memory)
{
    // Short, to catch up soon after the computer was off or without a network.
    m_timer.setInterval(30min);
    connect(&m_timer, &QTimer::timeout, this, &ReleaseFinder::lookIfDue);
}

ReleaseFinder::System ReleaseFinder::system() const
{
    return m_system;
}

std::optional<SystemRelease> ReleaseFinder::next() const
{
    return m_next;
}

QString ReleaseFinder::detailsUrl() const
{
    return m_next && !m_next->details.isEmpty() ? m_next->details : m_system.homepage;
}

void ReleaseFinder::setEnabled(bool enabled)
{
    if (enabled == m_enabled) {
        return;
    }
    m_enabled = enabled;
    if (!enabled) {
        m_timer.stop();
        m_next.reset();
        Q_EMIT changed();
        return;
    }
    m_timer.start();
    // What was found before is still true, unless the upgrade was done since.
    const SystemRelease known{.version = m_memory->nextRelease(), .details = m_memory->nextReleaseDetails()};
    m_next = choose({known}, m_system.version, QDateTime::currentDateTime());
    if (m_next) {
        Q_EMIT changed();
    }
    lookIfDue();
}

void ReleaseFinder::lookIfDue()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime last = m_memory->releasesChecked();
    if (!last.isValid() || last > now || last.addDays(1) <= now) {
        look();
    }
}

void ReleaseFinder::look()
{
    if (!m_enabled || m_looking) {
        return;
    }
    if (m_address.isEmpty()) {
        finish({}, true);
        return;
    }
    m_looking = true;
    QNetworkRequest request(m_address);
    request.setTransferTimeout(30s);
    // Tells nothing about this computer.
    request.setHeader(QNetworkRequest::UserAgentHeader, u"Upsy"_s);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received) {
        if (received > LargestDownload) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_looking = false;
        if (reply->error() != QNetworkReply::NoError) {
            qWarning("Could not look for new versions of the system: %s", qUtf8Printable(reply->errorString()));
            finish({}, false);
            return;
        }
        finish(fromDownload(reply->readAll(), m_system.name), true);
    });
}

void ReleaseFinder::finish(const QList<SystemRelease> &downloaded, bool complete)
{
    if (!m_enabled) {
        return;
    }
    // The distribution's own file first: it can have a web page for each release.
    const QList<SystemRelease> releases = fromMetainfo(m_system.metainfo) + downloaded;
    const auto next = choose(releases, m_system.version, QDateTime::currentDateTime());
    if (complete) {
        m_memory->setReleasesChecked(QDateTime::currentDateTime());
    } else if (!next) {
        return; // keep what an earlier look has found
    }
    m_memory->setNextRelease(next ? next->version : QString());
    m_memory->setNextReleaseDetails(next ? next->details : QString());
    if (next != m_next) {
        m_next = next;
        Q_EMIT changed();
    }
}

QList<SystemRelease> ReleaseFinder::fromMetainfo(const QString &file)
{
    if (!QFile::exists(file)) {
        return {};
    }
    AppStream::Metadata metadata;
    if (metadata.parseFile(file, AppStream::Metadata::FormatKindXml) != AppStream::Metadata::MetadataErrorNoError) {
        qWarning("Could not read %s: %s", qUtf8Printable(file), qUtf8Printable(metadata.lastError()));
        return {};
    }
    return releasesOf(metadata.component());
}

QList<SystemRelease> ReleaseFinder::fromDownload(const QByteArray &data, const QString &systemName)
{
    if (data.trimmed().startsWith('<')) {
        AppStream::Metadata metadata;
        if (metadata.parse(QString::fromUtf8(data), AppStream::Metadata::FormatKindXml) != AppStream::Metadata::MetadataErrorNoError) {
            qWarning("Could not understand the list of releases: %s", qUtf8Printable(metadata.lastError()));
            return {};
        }
        return releasesOf(metadata.component());
    }

    // {"collections": [{"name": "Fedora Linux", "version": "45", "status": "Active", …}, …]}
    QList<SystemRelease> result;
    const QJsonArray collections = QJsonDocument::fromJson(data).object().value("collections"_L1).toArray();
    if (collections.isEmpty()) {
        qWarning("The list of releases is empty or in an unknown format.");
    }
    for (const QJsonValue &value : collections) {
        const QJsonObject collection = value.toObject();
        const QString status = collection.value("status"_L1).toString();
        if (collection.value("name"_L1).toString() == systemName && status != "EOL"_L1) {
            result.append({.version = collection.value("version"_L1).toString(), .stable = status == "Active"_L1});
        }
    }
    return result;
}

std::optional<SystemRelease> ReleaseFinder::choose(const QList<SystemRelease> &releases, const QString &currentVersion, const QDateTime &now)
{
    // Rolling distributions and development versions have no number to go by.
    if (!isVersion(currentVersion)) {
        return {};
    }
    std::optional<SystemRelease> best;
    for (const SystemRelease &release : releases) {
        const bool usable = release.stable && isVersion(release.version) && !(release.released.isValid() && release.released > now)
            && !(release.endOfLife.isValid() && release.endOfLife <= now);
        if (!usable || AppStream::Utils::vercmpSimple(release.version, currentVersion) <= 0) {
            continue;
        }
        if (!best || AppStream::Utils::vercmpSimple(release.version, best->version) < 0) {
            best = release;
        }
    }
    return best;
}
