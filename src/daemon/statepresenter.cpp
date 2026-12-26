// SPDX-License-Identifier: GPL-2.0-or-later
#include "statepresenter.h"

#include "restartpolicy.h"

#include <KDesktopFile>
#include <KLocalizedString>
#include <KOSRelease>

#include <QLocale>
#include <QStandardPaths>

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
    case UpdateController::Installing:
        return i18nc("@info:status", "Installing updates (%1%)", m_controller->progress());
    case UpdateController::RestartToInstall:
        return i18nc("@info:status", "Restart to install updates");
    case UpdateController::RestartToFinish:
        return i18nc("@info:status", "Restart to finish updating");
    case UpdateController::RestartToUpgrade:
        return i18nc("@info:status %1 is a system and its version", "%1 is ready to install", upgradeName());
    case UpdateController::AppsNeedRestart:
        return m_controller->logOutNeeded() ? i18nc("@info:status", "Log out to finish updating")
                                            : i18nc("@info:status", "Updated, some programs need restarting");
    case UpdateController::Paused:
        return i18nc("@info:status", "Updates are paused");
    case UpdateController::Error:
        break;
    }
    return i18nc("@info:status", "Something went wrong");
}

QString StatePresenter::upgradeName() const
{
    return KOSRelease().name() + u' ' + m_controller->upgradeVersion();
}

QString StatePresenter::programNames() const
{
    QStringList names;
    const QStringList programs = m_controller->programsToRestart();
    for (const QString &program : programs) {
        // Either the name of a desktop file or of a package.
        const KDesktopFile file(QStandardPaths::ApplicationsLocation, program + ".desktop"_L1);
        const QString name = file.readName();
        names.append(name.isEmpty() ? program : name);
    }
    return QLocale().createSeparatedList(names);
}

/// What happens if the user does nothing.
QString StatePresenter::automaticNote() const
{
    if (!m_policy->mayAct()) {
        return {};
    }
    const bool restart = m_controller->state() != UpdateController::UpdatesAvailable;
    if (m_policy->insistence() == UpdateOptions::WhenAway) {
        return u' ' + (restart ? i18nc("@info", "The computer restarts by itself while you are away.") : i18nc("@info", "They are installed while you are away."));
    }
    const QString when = QLocale().toString(m_policy->deadline(), QLocale::ShortFormat);
    return u' ' + (restart ? i18nc("@info %1 is a date and time", "The computer restarts by itself after %1.", when)
                           : i18nc("@info %1 is a date and time", "They are installed by themselves after %1.", when));
}

QString StatePresenter::details() const
{
    switch (m_controller->state()) {
    case UpdateController::UpToDate: {
        const QDateTime last = m_controller->lastChecked();
        return last.isValid() ? i18nc("@info", "Last checked: %1", QLocale().toString(last, QLocale::ShortFormat)) : QString();
    }
    case UpdateController::UpdatesAvailable:
        if (!m_controller->restartReason().isEmpty()) {
            return i18nc("@info", "Better installed during a restart, because of %1.", m_controller->restartReason());
        }
        return m_controller->waitsForRestart() ? i18nc("@info", "Nothing has been downloaded yet.")
                                               : i18nc("@info", "You can keep working while they are installed.") + automaticNote();
    case UpdateController::Downloading:
        return i18nc("@info", "You can keep working.");
    case UpdateController::Installing:
        return i18nc("@info", "Please do not turn off the computer.");
    case UpdateController::RestartToInstall:
        if (m_controller->scheduled()) {
            return i18nc("@info", "The updates will be installed the next time the computer restarts or is turned on.") + automaticNote();
        }
        if (m_policy->mayAct()) {
            return i18nc("@info", "The updates are downloaded.") + automaticNote();
        }
        if (m_controller->skipsNextRestart()) {
            return i18nc("@info", "The updates are downloaded, but the next restart will not install them.");
        }
        return i18nc("@info", "The updates are downloaded. Nothing is installed until you choose how.");
    case UpdateController::RestartToFinish:
        return i18nc("@info", "The updates are installed, but the system is still using older files.") + automaticNote();
    case UpdateController::RestartToUpgrade:
        if (m_controller->upgradeScheduled()) {
            return i18nc("@info", "The next restart installs it, and the computer cannot be used meanwhile. That can take an hour or more.");
        }
        return i18nc("@info", "It is downloaded, and waits until you start it here. There are no other updates until you install or cancel it.");
    case UpdateController::AppsNeedRestart:
        if (m_controller->logOutNeeded()) {
            return i18nc("@info", "The updates are installed. Log out and in again when it suits you, no restart needed.");
        }
        return i18nc("@info %1 is a list of programs", "The updates are installed. Close and reopen these to use them: %1", programNames());
    case UpdateController::Paused:
        return i18nc("@info", "Until %1", QLocale().toString(m_controller->pausedUntil(), QLocale::ShortFormat));
    case UpdateController::Error:
        break;
    }
    return m_controller->errorText();
}
