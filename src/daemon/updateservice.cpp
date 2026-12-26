// SPDX-License-Identifier: GPL-2.0-or-later
#include "updateservice.h"

#include "releasefinder.h"
#include "restartpolicy.h"
#include "statepresenter.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QMetaEnum>
#include <QMetaProperty>

#include <utility>

using namespace Qt::StringLiterals;

namespace
{
const QString s_path = u"/Updates"_s;
const QString s_interface = u"org.upsy.Updates"_s;
}

UpdateService::UpdateService(UpdateController *controller, RestartPolicy *policy, const StatePresenter *presenter, RestartFunction restart, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_policy(policy)
    , m_presenter(presenter)
    , m_restart(std::move(restart))
{
    qDBusRegisterMetaType<QList<QVariantMap>>();
    connect(presenter, &StatePresenter::changed, this, &UpdateService::announceChanges);
    connect(controller, &UpdateController::readyToRestart, this, [this] {
        if (std::exchange(m_restartAfterScheduling, false)) {
            m_restart(m_unattended);
        }
    });
    connect(policy, &RestartPolicy::act, this, [this] {
        proceed(true);
    });
    connect(controller, &UpdateController::stateChanged, this, [this] {
        if (m_controller->state() == UpdateController::Error) {
            m_restartAfterScheduling = false;
        }
    });
}

QString UpdateService::name()
{
    return u"org.upsy.daemon"_s;
}

QString UpdateService::demoName()
{
    return u"org.upsy.daemon.demo"_s;
}

void UpdateService::setReleaseFinder(ReleaseFinder *finder)
{
    m_finder = finder;
    connect(finder, &ReleaseFinder::changed, this, &UpdateService::announceChanges);
    announceChanges();
}

void UpdateService::setLogOutFunction(const std::function<void()> &logOut)
{
    m_logOut = logOut;
}

void UpdateService::setDemoActions(const QList<DemoAction> &actions)
{
    m_demoActions = actions;
}

bool UpdateService::registerOnBus(const QString &name)
{
    auto bus = QDBusConnection::sessionBus();
    // The object first, so that it is there as soon as the name is.
    return bus.registerObject(s_path, this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllProperties)
        && bus.registerService(name);
}

void UpdateService::requestShow(const QString &name)
{
    QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(name, s_path, s_interface, u"Show"_s));
}

void UpdateService::announceChanges()
{
    QVariantMap changes;
    for (int i = metaObject()->propertyOffset(); i < metaObject()->propertyCount(); ++i) {
        const QMetaProperty property = metaObject()->property(i);
        const QString name = QString::fromLatin1(property.name());
        const QVariant value = property.read(this);
        if (m_announced.value(name) != value) {
            m_announced.insert(name, value);
            changes.insert(name, value);
        }
    }
    if (changes.isEmpty()) {
        return;
    }
    auto message = QDBusMessage::createSignal(s_path, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
    message << s_interface << changes << QStringList();
    QDBusConnection::sessionBus().send(message);
}

QString UpdateService::state() const
{
    return QString::fromLatin1(QMetaEnum::fromType<UpdateController::State>().valueToKey(m_controller->state()));
}

QString UpdateService::title() const
{
    return m_presenter->title();
}

QString UpdateService::details() const
{
    return m_presenter->details();
}

bool UpdateService::busy() const
{
    return m_controller->busy();
}

bool UpdateService::checking() const
{
    return m_controller->checking();
}

bool UpdateService::scheduled() const
{
    return m_controller->scheduled();
}

int UpdateService::progress() const
{
    return m_controller->progress();
}

bool UpdateService::logOutNeeded() const
{
    return m_controller->state() == UpdateController::AppsNeedRestart && m_controller->logOutNeeded();
}

bool UpdateService::canInstallDuringRestart() const
{
    return m_controller->canInstallDuringRestart();
}

QString UpdateService::failureReport() const
{
    return m_controller->failureReport();
}

QString UpdateService::newVersion() const
{
    // Once it is on its way, the state says so.
    const auto next = m_finder ? m_finder->next() : std::nullopt;
    return next && m_controller->upgradeVersion().isEmpty() ? next->version : QString();
}

QString UpdateService::newVersionName() const
{
    const QString version = newVersion();
    return version.isEmpty() ? QString() : m_finder->system().name + u' ' + version;
}

QString UpdateService::newVersionDetails() const
{
    return newVersion().isEmpty() ? QString() : m_finder->detailsUrl();
}

bool UpdateService::canUpgradeSystem() const
{
    return m_controller->canUpgradeSystem();
}

bool UpdateService::readyToUpgradeSystem() const
{
    return m_controller->readyToUpgradeSystem();
}

bool UpdateService::upgradeScheduled() const
{
    return m_controller->upgradeScheduled();
}

QStringList UpdateService::repositories() const
{
    return m_controller->repositories();
}

qlonglong UpdateService::restartAt() const
{
    const QDateTime end = m_policy->countdownEnd();
    return end.isValid() ? end.toMSecsSinceEpoch() : 0;
}

int UpdateService::snoozesLeft() const
{
    return m_policy->insistence() == UpdateOptions::Deadline ? m_policy->snoozesLeft() : 0;
}

QList<QVariantMap> UpdateService::updates() const
{
    QList<QVariantMap> result;
    const QVariantList updates = m_controller->updates();
    for (const QVariant &update : updates) {
        result.append(update.toMap());
    }
    return result;
}

QStringList UpdateService::demoActions() const
{
    QStringList result;
    for (const DemoAction &action : m_demoActions) {
        result.append(action.text);
    }
    return result;
}

void UpdateService::Check()
{
    m_controller->checkNow();
    if (m_finder) {
        m_finder->look();
    }
}

void UpdateService::Download()
{
    m_controller->download();
}

void UpdateService::InstallNow()
{
    m_controller->installNow();
}

void UpdateService::InstallAtNextRestart()
{
    m_controller->installAtNextRestart();
}

void UpdateService::CancelInstallAtNextRestart()
{
    m_controller->cancelInstallAtNextRestart();
}

void UpdateService::UpdateAndRestart()
{
    updateThenRestart(false);
}

void UpdateService::UpdateAndPowerOff()
{
    updateThenRestart(true);
}

void UpdateService::updateThenRestart(bool powerOff, bool unattended)
{
    if (m_controller->busy() || m_controller->state() != UpdateController::RestartToInstall) {
        return;
    }
    // Always schedule again, since the user may have picked another ending.
    m_restartAfterScheduling = true;
    m_unattended = unattended;
    m_controller->installAtNextRestart(powerOff, unattended);
}

void UpdateService::proceed(bool unattended)
{
    if (m_controller->busy()) {
        return;
    }
    switch (m_controller->state()) {
    case UpdateController::UpdatesAvailable:
        m_controller->installNow(unattended);
        break;
    case UpdateController::RestartToInstall:
        updateThenRestart(false, unattended);
        break;
    case UpdateController::RestartToFinish:
        m_restart(unattended);
        break;
    default:
        break;
    }
}

void UpdateService::DownloadUpgrade()
{
    m_controller->downloadUpgrade(newVersion());
}

void UpdateService::UpgradeAndRestart()
{
    if (m_controller->busy() || m_controller->state() != UpdateController::RestartToUpgrade) {
        return;
    }
    m_restartAfterScheduling = true;
    m_unattended = false;
    m_controller->upgradeAtNextRestart();
}

void UpdateService::CancelUpgrade()
{
    m_controller->cancelUpgrade();
}

void UpdateService::Restart()
{
    if (!m_controller->busy()) {
        m_restart(false);
    }
}

void UpdateService::LogOut()
{
    if (!m_controller->busy() && m_logOut) {
        m_logOut();
    }
}

void UpdateService::Pause(int days)
{
    m_controller->pause(days);
}

void UpdateService::Resume()
{
    m_controller->resume();
}

void UpdateService::Dismiss()
{
    m_controller->dismissAppsNeedRestart();
}

void UpdateService::Snooze()
{
    m_policy->snooze();
}

void UpdateService::Show()
{
    Q_EMIT ShowRequested();
}

void UpdateService::RunDemo(int index)
{
    if (index >= 0 && index < m_demoActions.size()) {
        m_demoActions.at(index).run();
    }
}
