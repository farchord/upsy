// SPDX-License-Identifier: GPL-2.0-or-later
#include "statepresenter.h"

#include "restartpolicy.h"

#include <KLocalizedString>
#include <KOSRelease>

#include <QLocale>

using namespace Qt::StringLiterals;

StatePresenter::StatePresenter(const UpdateController *controller, const RestartPolicy *policy, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_policy(policy)
{
    connect(policy, &RestartPolicy::changed, this, &StatePresenter::changed);
    connect(controller, &UpdateController::stateChanged, this, &StatePresenter::changed);
    connect(controller, &UpdateController::progressChanged, this, &StatePresenter::changed);
}

QString StatePresenter::title() const
{
    if (m_controller->checking()) {
        return i18nc("@info:status", "Checking for updates…");
    }
    switch (m_controller->state()) {
    case UpdateController::UpToDate:
        if (m_controller->waiting()) {
            return i18nc("@info:status There are updates, but not for now", "Nothing to do for now");
        }
        if (!m_controller->lastChecked().isValid()) {
            return i18nc("@info:status", "Not checked for updates yet");
        }
        return i18nc("@info:status", "%1 is up to date", KOSRelease().name());
    case UpdateController::UpdatesAvailable:
        return i18ncp("@info:status", "%1 update available", "%1 updates available", m_controller->updateCount());
    case UpdateController::Downloading:
        if (!m_controller->upgradeVersion().isEmpty()) {
            return i18nc("@info:status %1 is a system and its version", "Downloading %1 (%2%)", upgradeName(), m_controller->progress());
        }
        return i18nc("@info:status", "Downloading updates (%1%)", m_controller->progress());
    case UpdateController::RestartToInstall:
        return i18nc("@info:status", "Restart to install updates");
    case UpdateController::RestartToUpgrade:
        return i18nc("@info:status %1 is a system and its version", "%1 is ready to install", upgradeName());
    case UpdateController::Disabled:
        return i18nc("@info:status", "Updates are turned off");
    case UpdateController::Paused:
        return i18nc("@info:status", "Updates are paused");
    case UpdateController::Error:
        break;
    }
    if (m_controller->checkFailed()) {
        return i18nc("@info:status", "Could not check for updates");
    }
    return i18nc("@info:status", "Something went wrong");
}

QString StatePresenter::upgradeName() const
{
    return KOSRelease().name() + u' ' + m_controller->upgradeVersion();
}

/// How many updates there are, and how many of them matter for security.
QString StatePresenter::countNote() const
{
    const int count = m_controller->updateCount();
    const int security = m_controller->securityCount();
    if (count == 0) {
        return {}; // another program has prepared them
    }
    const QString updates = i18ncp("@info part of a sentence", "%1 update", "%1 updates", count);
    if (security == 0) {
        return i18nc("@info %1 is, for example, '12 updates'", "%1.", updates) + u' ';
    }
    if (count == 1) {
        return i18nc("@info", "1 update, a security fix.") + u' ';
    }
    return i18ncp("@info %2 is, for example, '12 updates'", "%2, 1 of them a security fix.", "%2, %1 of them security fixes.", security, updates) + u' ';
}

/// The same where the title already has the number of updates.
QString StatePresenter::securityNote() const
{
    const int security = m_controller->securityCount();
    if (security == 0) {
        return {};
    }
    if (m_controller->updateCount() == 1) {
        return i18nc("@info", "It is a security fix.") + u' ';
    }
    return i18ncp("@info about updates", "1 of them is a security fix.", "%1 of them are security fixes.", security) + u' ';
}

/// What happens if the user does nothing.
QString StatePresenter::automaticNote() const
{
    if (!m_policy->mayAct()) {
        return {};
    }
    const UpdateOptions &options = m_policy->options();
    if (options.condition == UpdateOptions::WhenLocked) {
        return u' '
            + i18ncp("@info",
                     "The computer also restarts by itself once the screen has been locked for a minute.",
                     "The computer also restarts by itself once the screen has been locked for %1 minutes.",
                     options.lockedMinutes);
    }
    const QString when = QLocale().toString(m_policy->deadline(), QLocale::ShortFormat);
    return u' ' + i18nc("@info %1 is a date and time", "The computer also restarts by itself after %1.", when);
}

/// Why there is a list of updates although the check has failed.
QString StatePresenter::earlierNote() const
{
    if (!m_controller->checkFailed() || m_controller->updateCount() == 0 || m_controller->waiting()) {
        return {};
    }
    const QDateTime last = m_controller->lastChecked();
    if (!last.isValid()) {
        return u'\n' + i18nc("@info", "The list of updates is from an earlier check.");
    }
    return u'\n' + i18nc("@info %1 is a date and time", "The list of updates is from the last check that worked, %1.", QLocale().toString(last, QLocale::ShortFormat));
}

/// About updates that came out before the next check is due, and when something happens with them.
QString StatePresenter::waitingNote() const
{
    const int count = m_controller->updateCount();
    const int security = m_controller->securityCount();
    QString text;
    if (security == 0) {
        text = i18ncp("@info", "You have 1 update ready to download.", "You have %1 updates ready to download.", count);
    } else if (count == 1) {
        text = i18nc("@info", "You have 1 update (a security fix) ready to download.");
    } else {
        text = i18ncp("@info %2 is the number of all updates",
                      "You have %2 updates (1 of them a security fix) ready to download.",
                      "You have %2 updates (%1 of them security fixes) ready to download.",
                      security,
                      count);
    }
    text += u'\n';

    const auto mode = m_policy->options().mode;
    const QDateTime next = m_controller->nextCheck();
    if (!next.isValid()) {
        if (mode == UpdateOptions::Passive) {
            return text + i18nc("@info", "You will be notified about them after the next restart.");
        }
        return text + i18nc("@info", "They will be downloaded after the next restart, and installed the time after that.");
    }
    const double hours = double(QDateTime::currentDateTime().secsTo(next)) / 3600;
    QString when;
    if (hours >= 36) {
        when = i18ncp("@info part of a sentence: They will be downloaded …", "in 1 day", "in %1 days", qRound(hours / 24));
    } else if (hours >= 1) {
        when = i18ncp("@info part of a sentence: They will be downloaded …", "in 1 hour", "in %1 hours", qRound(hours));
    } else {
        when = i18nc("@info part of a sentence: They will be downloaded …", "within the hour");
    }
    switch (mode) {
    case UpdateOptions::Passive:
        return text + i18nc("@info %1 is, for example, 'in 5 days'", "You will be notified about them %1.", when);
    case UpdateOptions::Automatic:
        return text + i18nc("@info %1 is, for example, 'in 5 days'", "They will be downloaded %1, and installed the next time you restart after that.", when);
    case UpdateOptions::Forceful:
        break;
    }
    return text + i18nc("@info %1 is, for example, 'in 5 days'", "They will be downloaded %1. After that, the computer restarts by itself to install them.", when);
}

QString StatePresenter::details() const
{
    switch (m_controller->state()) {
    case UpdateController::UpToDate: {
        if (m_controller->waiting()) {
            return waitingNote();
        }
        const QDateTime last = m_controller->lastChecked();
        return last.isValid() ? i18nc("@info", "Last checked: %1", QLocale().toString(last, QLocale::ShortFormat)) : QString();
    }
    case UpdateController::UpdatesAvailable:
        if (!m_controller->canInstallDuringRestart()) {
            return securityNote() + i18nc("@info", "This system cannot install updates during a restart, so please install them in another way.");
        }
        return securityNote() + i18nc("@info", "Nothing has been downloaded yet.");
    case UpdateController::Downloading:
        return i18nc("@info", "You can keep working.");
    case UpdateController::RestartToInstall:
        if (m_controller->scheduled()) {
            return countNote() + i18nc("@info", "The next time the computer restarts or is turned on, they will be installed.") + automaticNote();
        }
        if (m_controller->skipsNextRestart()) {
            return countNote() + i18nc("@info", "Everything is downloaded, but the next restart will not install it.");
        }
        return countNote() + i18nc("@info", "Everything is downloaded. Nothing is installed until you restart from here.");
    case UpdateController::RestartToUpgrade:
        if (m_controller->upgradeScheduled()) {
            return i18nc("@info", "The next restart installs it, and the computer cannot be used meanwhile. That can take an hour or more.");
        }
        return i18nc("@info", "It is downloaded, and waits until you start it here. There are no other updates until you install or cancel it.");
    case UpdateController::Disabled:
        return i18nc("@info", "Nothing is checked, downloaded or installed until you enable this in the settings.");
    case UpdateController::Paused:
        return i18nc("@info", "Until %1", QLocale().toString(m_controller->pausedUntil(), QLocale::ShortFormat));
    case UpdateController::Error:
        break;
    }
    return m_controller->errorText() + earlierNote();
}
