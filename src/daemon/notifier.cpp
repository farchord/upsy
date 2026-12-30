// SPDX-License-Identifier: GPL-2.0-or-later
#include "notifier.h"

#include "releasefinder.h"
#include "restartpolicy.h"
#include "statepresenter.h"

#include <KLocalizedString>
#include <KOSRelease>

#include <chrono>
#include <utility>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

Notifier::Notifier(const UpdateController *controller, RestartPolicy *policy, const StatePresenter *presenter, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_policy(policy)
    , m_presenter(presenter)
{
    connect(controller, &UpdateController::stateChanged, this, &Notifier::announceError);
    connect(controller, &UpdateController::updatesInstalled, this, [this](UpdateController::Outcome outcome) {
        if (outcome == UpdateController::UpgradedSystem) {
            notify(u"updatesInstalled"_s,
                   i18nc("@title:notification", "Upgrade finished"),
                   i18nc("@info %1 is a system and its version", "Welcome to %1.", KOSRelease().prettyName()));
            return;
        }
        notify(u"updatesInstalled"_s, i18nc("@title:notification", "Updates installed"), i18nc("@info", "They were installed during the restart."));
    });
    connect(&m_countdownTick, &QTimer::timeout, this, [this] {
        const QString title = countdownTitle();
        if (m_countdown && m_countdown->title() != title) {
            m_countdown->setTitle(title); // changes the one on the screen
        }
    });
    connect(policy, &RestartPolicy::announce, this, &Notifier::announceUpdates);
    connect(policy, &RestartPolicy::countdownStarted, this, &Notifier::showCountdown);
    connect(policy, &RestartPolicy::countdownStopped, this, [this] {
        m_countdownTick.stop();
        if (m_countdown) {
            m_countdown->close();
        }
    });
}

void Notifier::announceError()
{
    const auto state = m_controller->state();
    if (std::exchange(m_shown, state) != state && state == UpdateController::Error) {
        notify(u"error"_s, m_presenter->title(), m_presenter->details());
    }
}

void Notifier::announceUpdates()
{
    const bool available = m_controller->state() == UpdateController::UpdatesAvailable;
    notify(available ? u"updatesAvailable"_s : u"restartNeeded"_s, m_presenter->title(), m_presenter->details());
}

void Notifier::announceRelease(const ReleaseFinder &finder, UpdateMemory *memory)
{
    const auto next = finder.next();
    if (!next || next->version == memory->announcedRelease() || memory->pausedUntil() > QDateTime::currentDateTime()) {
        return;
    }
    memory->setAnnouncedRelease(next->version);
    notify(u"newVersion"_s,
           i18nc("@title:notification %1 is a system and its version", "%1 is available", finder.system().name + u' ' + next->version),
           i18nc("@info", "There is no hurry. Your system stays as it is until you decide to upgrade."));
}

void Notifier::showCountdown()
{
    if (m_countdown) {
        m_countdown->close();
    }
    m_countdown = notify(u"restartSoon"_s,
                         countdownTitle(),
                         i18nc("@info", "This installs the updates. Please save your work."),
                         KNotification::Persistent);
    auto proceed = m_countdown->addAction(i18nc("@action:button", "Restart Now"));
    connect(proceed, &KNotificationAction::activated, this, &Notifier::proceedRequested);
    if (m_policy->snoozesLeft() > 0) {
        auto snooze = m_countdown->addAction(i18nc("@action:button", "Postpone 1 Hour"));
        connect(snooze, &KNotificationAction::activated, m_policy, &RestartPolicy::snooze);
    }
    m_countdownTick.start(1s);
}

QString Notifier::countdownTitle() const
{
    const qint64 left = QDateTime::currentDateTime().msecsTo(m_policy->countdownEnd());
    const int minutes = std::max(1, int((left + 59'999) / 60'000));
    return i18ncp("@title:notification", "Restarting in 1 minute", "Restarting in %1 minutes", minutes);
}

void Notifier::pretendRestart()
{
    notify(u"updatesInstalled"_s, i18nc("@title:notification", "Demo: the computer would restart now"), i18nc("@info", "Nothing really happens."));
}

KNotification *Notifier::notify(const QString &event, const QString &title, const QString &text, KNotification::NotificationFlags flags)
{
    auto notification = new KNotification(event, flags);
    notification->setTitle(title);
    notification->setText(text.toHtmlEscaped());
    auto open = notification->addDefaultAction(i18nc("@action:button", "Open"));
    connect(open, &KNotificationAction::activated, this, &Notifier::showRequested);
    // Later, so that the caller can add buttons.
    QMetaObject::invokeMethod(notification, &KNotification::sendEvent, Qt::QueuedConnection);
    return notification;
}
