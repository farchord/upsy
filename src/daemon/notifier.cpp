// SPDX-License-Identifier: GPL-2.0-or-later
#include "notifier.h"

#include "releasefinder.h"
#include "restartpolicy.h"
#include "statepresenter.h"

#include <KLocalizedString>
#include <KOSRelease>

#include <QLocale>

using namespace Qt::StringLiterals;

Notifier::Notifier(const UpdateController *controller, RestartPolicy *policy, const StatePresenter *presenter, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_policy(policy)
    , m_presenter(presenter)
{
    connect(controller, &UpdateController::stateChanged, this, &Notifier::refresh);
    connect(controller, &UpdateController::updatesInstalled, this, [this](UpdateController::Outcome outcome) {
        if (m_policy->insistence() == UpdateOptions::Quiet) {
            return;
        }
        if (outcome == UpdateController::UpgradedSystem) {
            notify(u"updatesInstalled"_s,
                   i18nc("@title:notification", "Upgrade finished"),
                   i18nc("@info %1 is a system and its version", "Welcome to %1.", KOSRelease().prettyName()));
            return;
        }
        notify(u"updatesInstalled"_s,
               i18nc("@title:notification", "Updates installed"),
               outcome == UpdateController::InstalledOffline ? i18nc("@info", "They were installed during the restart.")
                                                            : i18nc("@info", "Nothing needs to be restarted."));
    });
    connect(policy, &RestartPolicy::remind, this, &Notifier::announceState);
    connect(policy, &RestartPolicy::countdownStarted, this, &Notifier::showCountdown);
    connect(policy, &RestartPolicy::countdownStopped, this, [this] {
        if (m_countdown) {
            m_countdown->close();
        }
    });
}

void Notifier::refresh()
{
    const auto state = m_controller->state();
    if (state == m_shown || (state == UpdateController::UpdatesAvailable && m_controller->busy())) {
        return;
    }
    m_shown = state;
    announceState();
}

void Notifier::announceState()
{
    if (m_policy->insistence() == UpdateOptions::Quiet) {
        return;
    }
    switch (m_controller->state()) {
    case UpdateController::UpdatesAvailable:
        notify(u"updatesAvailable"_s, m_presenter->title(), m_presenter->details());
        break;
    case UpdateController::RestartToInstall:
    case UpdateController::RestartToFinish:
    case UpdateController::RestartToUpgrade:
    case UpdateController::AppsNeedRestart:
        notify(u"restartNeeded"_s, m_presenter->title(), m_presenter->details());
        break;
    case UpdateController::Error:
        notify(u"error"_s, m_presenter->title(), m_presenter->details());
        break;
    default:
        break;
    }
}

void Notifier::announceRelease(const ReleaseFinder &finder, UpdateMemory *memory)
{
    const auto next = finder.next();
    if (!next || next->version == memory->announcedRelease() || m_policy->insistence() == UpdateOptions::Quiet
        || memory->pausedUntil() > QDateTime::currentDateTime()) {
        return;
    }
    memory->setAnnouncedRelease(next->version);
    notify(u"newVersion"_s,
           i18nc("@title:notification %1 is a system and its version", "%1 is available", finder.system().name + u' ' + next->version),
           i18nc("@info", "There is no hurry. Your system stays as it is until you decide to upgrade."));
}

void Notifier::showCountdown()
{
    const QString when = QLocale().toString(m_policy->countdownEnd().time(), QLocale::ShortFormat);
    const bool restart = m_controller->state() != UpdateController::UpdatesAvailable;
    const bool whenAway = m_policy->insistence() == UpdateOptions::WhenAway;
    const QString title = restart ? i18nc("@title:notification %1 is a time", "Restarting at %1", when)
                                  : i18nc("@title:notification %1 is a time", "Installing updates at %1", when);
    QString text = whenAway ? i18nc("@info", "Move the mouse or press a key to stop this.") : i18nc("@info", "The updates have waited long enough.");
    if (restart && !whenAway) {
        text += u' ' + i18nc("@info", "Please save your work.");
    }
    m_countdown = notify(u"restartSoon"_s, title, text, KNotification::Persistent);
    auto proceed = m_countdown->addAction(restart ? i18nc("@action:button", "Restart…") : i18nc("@action:button", "Install Now"));
    connect(proceed, &KNotificationAction::activated, this, &Notifier::proceedRequested);
    if (!whenAway && m_policy->snoozesLeft() > 0) {
        auto snooze = m_countdown->addAction(i18ncp("@action:button", "Later (once more)", "Later (%1 times left)", m_policy->snoozesLeft()));
        connect(snooze, &KNotificationAction::activated, m_policy, &RestartPolicy::snooze);
    }
}

void Notifier::pretendRestart()
{
    notify(u"updatesInstalled"_s, i18nc("@title:notification", "Demo: the computer would restart now"), i18nc("@info", "Nothing really happens."));
}

void Notifier::pretendLogOut()
{
    notify(u"updatesInstalled"_s, i18nc("@title:notification", "Demo: you would be logged out now"), i18nc("@info", "Nothing really happens."));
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
