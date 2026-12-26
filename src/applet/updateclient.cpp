// SPDX-License-Identifier: GPL-2.0-or-later
#include "updateclient.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

using namespace Qt::StringLiterals;

namespace
{
const QString s_path = u"/Updates"_s;
const QString s_interface = u"org.upsy.Updates"_s;
const QString s_properties = u"org.freedesktop.DBus.Properties"_s;
// The first one that is running is followed.
const QStringList s_services{u"org.upsy.daemon.demo"_s, u"org.upsy.daemon"_s};
}

UpdateClient::UpdateClient(QObject *parent)
    : QObject(parent)
    , m_bus(QDBusConnection::sessionBus())
    , m_watcher(new QDBusServiceWatcher(this))
{
    m_watcher->setConnection(m_bus);
    m_watcher->setWatchedServices(s_services);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &service) {
        if (service == m_service) {
            // Another process may have taken over; forget what the old one said.
            follow({});
        }
        chooseService();
    });
    chooseService();
}

void UpdateClient::chooseService()
{
    auto watcher = new QDBusPendingCallWatcher(m_bus.interface()->asyncCall(u"ListNames"_s), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QDBusPendingReply<QStringList> names = *watcher;
        for (const QString &service : s_services) {
            if (names.isValid() && names.value().contains(service)) {
                follow(service);
                return;
            }
        }
        follow({});
    });
}

void UpdateClient::follow(const QString &service)
{
    if (service == m_service) {
        return;
    }
    const auto changedSlot = SLOT(onPropertiesChanged(QString,QVariantMap,QStringList));
    if (!m_service.isEmpty()) {
        m_bus.disconnect(m_service, s_path, s_properties, u"PropertiesChanged"_s, this, changedSlot);
        m_bus.disconnect(m_service, s_path, s_interface, u"ShowRequested"_s, this, SIGNAL(showRequested()));
    }
    m_service = service;
    m_values.clear();
    m_updates.clear();
    Q_EMIT changed();
    Q_EMIT updatesChanged();
    Q_EMIT demoActionsChanged();
    if (service.isEmpty()) {
        return;
    }

    m_bus.connect(service, s_path, s_properties, u"PropertiesChanged"_s, this, changedSlot);
    m_bus.connect(service, s_path, s_interface, u"ShowRequested"_s, this, SIGNAL(showRequested()));
    auto message = QDBusMessage::createMethodCall(service, s_path, s_properties, u"GetAll"_s);
    message << s_interface;
    auto watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, service] {
        watcher->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        if (service != m_service) {
            return;
        }
        if (reply.isError()) {
            qWarning("Could not reach the update program: %s", qUtf8Printable(reply.error().message()));
            return;
        }
        apply(reply.value());
    });
}

void UpdateClient::onPropertiesChanged(const QString &interface, const QVariantMap &changes, const QStringList &)
{
    // Before the first full answer there is nothing to update yet.
    if (interface == s_interface && available()) {
        apply(changes);
    }
}

void UpdateClient::apply(const QVariantMap &changes)
{
    m_values.insert(changes);
    if (changes.contains(u"Updates"_s)) {
        const auto updates = qdbus_cast<QList<QVariantMap>>(changes.value(u"Updates"_s));
        m_updates = QVariantList(updates.cbegin(), updates.cend());
        Q_EMIT updatesChanged();
    }
    if (changes.contains(u"DemoActions"_s)) {
        Q_EMIT demoActionsChanged();
    }
    Q_EMIT changed();
}

void UpdateClient::call(const QString &method, const QVariantList &arguments)
{
    if (m_service.isEmpty()) {
        return;
    }
    auto message = QDBusMessage::createMethodCall(m_service, s_path, s_interface, method);
    message.setArguments(arguments);
    m_bus.asyncCall(message);
}

bool UpdateClient::available() const
{
    return !m_values.isEmpty();
}

QString UpdateClient::state() const
{
    return m_values.value(u"State"_s).toString();
}

QIcon UpdateClient::icon(const QString &state, const QColor &textColor)
{
    return m_icons.icon(state, textColor);
}

QString UpdateClient::title() const
{
    return m_values.value(u"Title"_s).toString();
}

QString UpdateClient::details() const
{
    return m_values.value(u"Details"_s).toString();
}

bool UpdateClient::busy() const
{
    return m_values.value(u"Busy"_s).toBool();
}

bool UpdateClient::checking() const
{
    return m_values.value(u"Checking"_s).toBool();
}

bool UpdateClient::scheduled() const
{
    return m_values.value(u"Scheduled"_s).toBool();
}

int UpdateClient::progress() const
{
    return m_values.value(u"Progress"_s).toInt();
}

bool UpdateClient::logOutNeeded() const
{
    return m_values.value(u"LogOutNeeded"_s).toBool();
}

bool UpdateClient::canInstallDuringRestart() const
{
    return m_values.value(u"CanInstallDuringRestart"_s, true).toBool();
}

QString UpdateClient::failureReport() const
{
    return m_values.value(u"FailureReport"_s).toString();
}

QString UpdateClient::newVersion() const
{
    return m_values.value(u"NewVersion"_s).toString();
}

QString UpdateClient::newVersionName() const
{
    return m_values.value(u"NewVersionName"_s).toString();
}

QString UpdateClient::newVersionDetails() const
{
    return m_values.value(u"NewVersionDetails"_s).toString();
}

bool UpdateClient::canUpgradeSystem() const
{
    return m_values.value(u"CanUpgradeSystem"_s).toBool();
}

bool UpdateClient::readyToUpgradeSystem() const
{
    return m_values.value(u"ReadyToUpgradeSystem"_s).toBool();
}

bool UpdateClient::upgradeScheduled() const
{
    return m_values.value(u"UpgradeScheduled"_s).toBool();
}

QStringList UpdateClient::repositories() const
{
    return m_values.value(u"Repositories"_s).toStringList();
}

qlonglong UpdateClient::restartAt() const
{
    return m_values.value(u"RestartAt"_s).toLongLong();
}

int UpdateClient::snoozesLeft() const
{
    return m_values.value(u"SnoozesLeft"_s).toInt();
}

QVariantList UpdateClient::updates() const
{
    return m_updates;
}

QStringList UpdateClient::demoActions() const
{
    return m_values.value(u"DemoActions"_s).toStringList();
}

void UpdateClient::start()
{
    auto message = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"StartServiceByName"_s);
    message << s_services.constLast() << 0U;
    m_bus.asyncCall(message);
}

void UpdateClient::check()
{
    call(u"Check"_s);
}

void UpdateClient::download()
{
    call(u"Download"_s);
}

void UpdateClient::installNow()
{
    call(u"InstallNow"_s);
}

void UpdateClient::cancelInstallAtNextRestart()
{
    call(u"CancelInstallAtNextRestart"_s);
}

void UpdateClient::updateAndRestart()
{
    call(u"UpdateAndRestart"_s);
}

void UpdateClient::updateAndPowerOff()
{
    call(u"UpdateAndPowerOff"_s);
}

void UpdateClient::downloadUpgrade()
{
    call(u"DownloadUpgrade"_s);
}

void UpdateClient::upgradeAndRestart()
{
    call(u"UpgradeAndRestart"_s);
}

void UpdateClient::cancelUpgrade()
{
    call(u"CancelUpgrade"_s);
}

void UpdateClient::restart()
{
    call(u"Restart"_s);
}

void UpdateClient::logOut()
{
    call(u"LogOut"_s);
}

void UpdateClient::pause(int days)
{
    call(u"Pause"_s, {days});
}

void UpdateClient::resume()
{
    call(u"Resume"_s);
}

void UpdateClient::dismiss()
{
    call(u"Dismiss"_s);
}

void UpdateClient::snooze()
{
    call(u"Snooze"_s);
}

void UpdateClient::runDemo(int index)
{
    call(u"RunDemo"_s, {index});
}
