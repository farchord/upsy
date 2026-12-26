// SPDX-License-Identifier: GPL-2.0-or-later
#include "updatecontroller.h"

#include "failurereport.h"
#include "restartpackages.h"

#include <AppStreamQt/utils.h>

#include <QCryptographicHash>
#include <QFile>
#include <QSysInfo>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <utility>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

UpdateController::UpdateController(UpdateBackend *backend, UpdateMemory *memory, QObject *parent)
    : QObject(parent)
    , m_backend(backend)
    , m_memory(memory)
    , m_systemVersion(QSysInfo::productVersion())
{
    // A short tick rather than one long timer: a computer that was off or
    // asleep when a check was due then catches up soon after.
    m_timer.setInterval(10min);
    connect(&m_timer, &QTimer::timeout, this, &UpdateController::checkIfDue);

    m_lookAgain.setSingleShot(true);
    m_lookAgain.setInterval(10s);
    connect(&m_lookAgain, &QTimer::timeout, this, &UpdateController::onChangedElsewhere);

    connect(backend, &UpdateBackend::offlineStatus, this, &UpdateController::onOfflineStatus);
    connect(backend, &UpdateBackend::checked, this, &UpdateController::onChecked);
    connect(backend, &UpdateBackend::outdatedPrograms, this, &UpdateController::onOutdatedPrograms);
    connect(backend, &UpdateBackend::failed, this, &UpdateController::onFailed);
    connect(backend, &UpdateBackend::installed, this, &UpdateController::onInstalled);
    connect(backend, &UpdateBackend::changedElsewhere, this, &UpdateController::onChangedElsewhere);
    connect(backend, &UpdateBackend::investigated, this, &UpdateController::onInvestigated);
    connect(backend, &UpdateBackend::progress, this, &UpdateController::setProgress);
    connect(backend, &UpdateBackend::staged, this, [this] {
        m_operation = Operation::None;
        m_offline = {};
        m_offline.staged = true;
        rememberStaged();
        settle();
    });
    connect(backend, &UpdateBackend::upgradePrepared, this, &UpdateController::onUpgradePrepared);
    connect(backend, &UpdateBackend::upgradeCancelled, this, &UpdateController::onUpgradeCancelled);
    connect(backend, &UpdateBackend::repositories, this, [this](const QStringList &names) {
        m_repositories = names;
        Q_EMIT stateChanged();
    });
    connect(backend, &UpdateBackend::scheduled, this, [this] {
        if (std::exchange(m_operation, Operation::None) == Operation::ScheduleUpgrade) {
            m_offline.upgradeScheduled = true;
            m_memory->setUpgrade(bootId(), m_offline.upgradeTo);
            rest();
            Q_EMIT readyToRestart(false);
            return;
        }
        m_offline.scheduled = true;
        m_memory->setScheduledInBoot(bootId());
        m_memory->setMayReschedule(m_options.autoDownload && waitsForRestart());
        rest();
        if (!m_automatic) {
            Q_EMIT readyToRestart(m_powerOff);
        }
    });
    connect(backend, &UpdateBackend::unscheduled, this, [this] {
        m_operation = Operation::None;
        m_offline.scheduled = false;
        m_memory->setScheduledInBoot({});
        if (!m_automatic) {
            m_memory->setSkippedInBoot(bootId());
        }
        settle();
    });
    connect(backend, &UpdateBackend::installStarted, this, [this] {
        setProgress(0);
        setState(Installing);
    });
}

void UpdateController::setOptions(const UpdateOptions &options)
{
    m_options = options;
    m_scheduleRefused = false;
    judgeUpdates();
    if (busy() || !m_timer.isActive()) {
        return; // looked at again when the running operation ends
    }
    if (shouldDownload()) {
        startStage(false);
        return;
    }
    if (m_state == UpdatesAvailable || m_state == RestartToInstall) {
        settle();
    }
    checkIfDue();
}

void UpdateController::setAbilities(const SystemAbilities &abilities)
{
    m_abilities = abilities;
}

void UpdateController::setSystemVersion(const QString &version)
{
    m_systemVersion = version;
}

bool UpdateController::canInstallDuringRestart() const
{
    return m_abilities.installDuringRestart;
}

/// Why nothing works on this system; empty if it does.
QString UpdateController::problemText() const
{
    switch (m_abilities.problem) {
    case SystemAbilities::None:
        break;
    case SystemAbilities::ImageBased:
        return tr("This system is updated as a whole image, which is not supported yet.");
    case SystemAbilities::UnknownBackend:
        return tr("PackageKit uses \"%1\" on this system, which is not supported yet.").arg(m_abilities.backend);
    case SystemAbilities::NoUpdates:
        return tr("PackageKit cannot install updates on this system.");
    }
    return {};
}

void UpdateController::start()
{
    if (m_abilities.problem != SystemAbilities::None) {
        restingState();
        return;
    }
    m_timer.start();
    m_known = false;
    m_stagedByUser = false;
    m_scheduleRefused = false;
    m_leftovers = {};
    // After logging out and in, the system is still the one that needs a restart.
    m_leftovers.system = !bootId().isEmpty() && m_memory->restartNeededInBoot() == bootId();
    m_leftovers.session = !sessionId().isEmpty() && m_memory->logOutNeededInSession() == sessionId();
    if (m_abilities.systemUpgrade) {
        m_backend->findRepositories();
    }
    begin(Operation::Status);
    m_backend->queryOfflineStatus();
}

UpdateController::State UpdateController::state() const
{
    return m_state;
}

bool UpdateController::busy() const
{
    return m_operation != Operation::None;
}

bool UpdateController::checking() const
{
    return m_operation == Operation::Check;
}

bool UpdateController::reading() const
{
    return m_operation == Operation::Status || m_operation == Operation::Recheck || m_operation == Operation::Check
        || m_operation == Operation::Investigate;
}

bool UpdateController::scheduled() const
{
    return m_offline.scheduled;
}

int UpdateController::progress() const
{
    return m_progress;
}

int UpdateController::updateCount() const
{
    return int(m_updates.size());
}

QVariantList UpdateController::updates() const
{
    const QList<PendingUpdate> &source = m_offline.upgradeTo.isEmpty() ? m_updates : m_upgradeChanges;
    QVariantList list;
    list.reserve(source.size());
    for (const PendingUpdate &update : source) {
        list.append(QVariantMap{
            {u"name"_s, update.name},
            {u"version"_s, update.version},
            {u"arch"_s, update.arch},
            {u"repository"_s, update.repository},
            {u"action"_s, update.action},
            {u"description"_s, update.description},
        });
    }
    return list;
}

QString UpdateController::errorText() const
{
    return m_error;
}

QString UpdateController::failureReport() const
{
    return m_report.isEmpty() ? m_memory->failureReport() : m_report;
}

bool UpdateController::logOutNeeded() const
{
    return m_leftovers.session;
}

QStringList UpdateController::programsToRestart() const
{
    return m_leftovers.programs;
}

QDateTime UpdateController::lastChecked() const
{
    return m_memory->lastChecked();
}

QDateTime UpdateController::pausedUntil() const
{
    return m_memory->pausedUntil();
}

bool UpdateController::waitsForRestart() const
{
    switch (m_options.installMode) {
    case UpdateOptions::OnRestart:
        return true;
    case UpdateOptions::RightAway:
        return false;
    case UpdateOptions::Smart:
        break;
    }
    // Without a list of updates there is nothing to judge, so play safe.
    return m_updates.isEmpty() || !m_restartReason.isEmpty();
}

QString UpdateController::restartReason() const
{
    return m_restartReason;
}

bool UpdateController::skipsNextRestart() const
{
    return !m_offline.scheduled && !bootId().isEmpty() && m_memory->skippedInBoot() == bootId();
}

bool UpdateController::updatesKnown() const
{
    return m_known;
}

void UpdateController::judgeUpdates()
{
    m_restartReason = m_options.installMode == UpdateOptions::Smart ? RestartPackages::firstMatch(m_updates, m_options.restartPackages) : QString();
}

bool UpdateController::canUpgradeSystem() const
{
    return m_abilities.systemUpgrade;
}

bool UpdateController::readyToUpgradeSystem() const
{
    if (busy() || !m_abilities.systemUpgrade || !m_updates.isEmpty() || !m_offline.upgradeTo.isEmpty()) {
        return false;
    }
    return m_state == UpToDate || m_state == AppsNeedRestart || (m_state == Error && !m_offline.scheduled && !m_leftovers.system);
}

QString UpdateController::upgradeVersion() const
{
    return m_operation == Operation::PrepareUpgrade ? m_upgradeVersion : m_offline.upgradeTo;
}

bool UpdateController::upgradeScheduled() const
{
    return m_offline.upgradeScheduled;
}

QStringList UpdateController::repositories() const
{
    return m_repositories;
}

void UpdateController::downloadUpgrade(const QString &version)
{
    if (!readyToUpgradeSystem() || version.isEmpty()) {
        return;
    }
    // The last check may have been a while ago, or about security updates alone.
    startCheck(true, true, UpdateBackend::Scope::Everything);
    m_upgradeWanted = version;
}

void UpdateController::upgradeAtNextRestart()
{
    if (busy() || m_offline.upgradeTo.isEmpty()) {
        return;
    }
    begin(Operation::ScheduleUpgrade);
    m_backend->scheduleUpgrade();
}

void UpdateController::cancelUpgrade()
{
    if (busy() || m_offline.upgradeTo.isEmpty()) {
        return;
    }
    begin(Operation::CancelUpgrade);
    m_backend->cancelUpgrade(true);
}

void UpdateController::onUpgradePrepared(const QList<PendingUpdate> &changes)
{
    m_operation = Operation::None;
    m_offline = {};
    m_offline.upgradeTo = m_upgradeVersion;
    // What the user may want to keep comes first.
    m_upgradeChanges = changes;
    std::ranges::stable_partition(m_upgradeChanges, [](const PendingUpdate &change) {
        return change.action == "Remove"_L1;
    });
    rest();
}

void UpdateController::onUpgradeCancelled()
{
    const Operation operation = std::exchange(m_operation, Operation::None);
    m_offline = {};
    m_upgradeChanges.clear();
    m_memory->setUpgrade({}, {});
    if (operation == Operation::ClearFailedUpgrade) {
        explainFailedUpgrade();
    } else {
        startCheck(false, false, lastScope());
    }
}

void UpdateController::explainFailedUpgrade()
{
    explain(m_upgradeProblem, FailureContext::UpgradeDuringRestart);
}

void UpdateController::checkNow()
{
    if (!busy() && !m_offline.upgradeTo.isEmpty()) {
        // Looking for updates would find those for the new version.
        begin(Operation::Recheck);
        m_backend->queryOfflineStatus();
    } else if (!busy() && m_abilities.problem == SystemAbilities::None) {
        startCheck(true, true, UpdateBackend::Scope::Everything);
    }
}

void UpdateController::download()
{
    if (!busy() && !m_updates.isEmpty() && m_abilities.installDuringRestart) {
        m_stagedByUser = true;
        startStage(true);
    }
}

void UpdateController::installNow(bool unattended)
{
    if (busy() || m_updates.isEmpty()) {
        return;
    }
    m_byUser = !unattended;
    begin(Operation::Install);
    setProgress(0);
    setState(Downloading);
    m_backend->installNow(!unattended);
}

void UpdateController::installAtNextRestart(bool thenPowerOff, bool unattended)
{
    if (busy() || !m_offline.staged) {
        return;
    }
    m_byUser = !unattended;
    m_powerOff = thenPowerOff;
    m_memory->setSkippedInBoot({});
    startSchedule(false);
}

void UpdateController::cancelInstallAtNextRestart()
{
    if (busy() || !m_offline.scheduled) {
        return;
    }
    m_byUser = true;
    startUnschedule(false);
}

void UpdateController::pause(int days)
{
    m_memory->setPausedUntil(QDateTime::currentDateTime().addDays(days));
    if (!busy()) {
        settle();
    }
}

void UpdateController::resume()
{
    m_memory->setPausedUntil({});
    if (!busy()) {
        settle();
        checkIfDue();
    }
}

void UpdateController::dismissAppsNeedRestart()
{
    if (m_state == AppsNeedRestart) {
        m_leftovers = {};
        m_memory->setLogOutNeededInSession({});
        restingState();
    }
}

void UpdateController::begin(Operation operation)
{
    m_operation = operation;
    m_begun = QDateTime::currentDateTime();
    Q_EMIT stateChanged();
}

void UpdateController::setState(State state)
{
    m_state = state;
    Q_EMIT stateChanged();
}

void UpdateController::setProgress(int percent)
{
    if (m_progress != percent) {
        m_progress = percent;
        Q_EMIT progressChanged();
    }
}

/// The state to show when nothing is running, most urgent first.
void UpdateController::restingState()
{
    m_error.clear();
    m_report.clear();
    if (m_abilities.problem != SystemAbilities::None) {
        m_error = problemText();
        setState(Error);
    } else if (m_offline.scheduled) {
        // Shown even while paused: the next restart will install something.
        setState(RestartToInstall);
    } else if (!m_offline.upgradeTo.isEmpty()) {
        setState(RestartToUpgrade);
    } else if (m_leftovers.system) {
        setState(RestartToFinish);
    } else if (m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        setState(Paused);
    } else if (m_offline.staged && (waitsForRestart() || m_stagedByUser)) {
        setState(RestartToInstall);
    } else if (!m_updates.isEmpty()) {
        setState(UpdatesAvailable);
    } else if (m_leftovers.session || !m_leftovers.programs.isEmpty()) {
        setState(AppsNeedRestart);
    } else {
        setState(UpToDate);
    }
}

/// Whether an ordinary restart should install the updates, once they are downloaded.
bool UpdateController::wantsSchedule() const
{
    return (waitsForRestart() || m_stagedByUser) && m_memory->pausedUntil() <= QDateTime::currentDateTime()
        && m_memory->skippedInBoot() != bootId()
        // Trying the same again at every restart would only cost the user time.
        && (m_updates.isEmpty() || m_memory->failedFingerprint() != fingerprint());
}

/// Makes the next restart install the updates or not, as the options ask for, and then rests.
void UpdateController::settle(bool keepError)
{
    m_keepError = keepError && m_state == Error;
    if (!m_offline.upgradeTo.isEmpty()) {
        rest();
    } else if (!m_offline.scheduled && m_offline.staged && wantsSchedule() && !m_scheduleRefused) {
        m_byUser = false;
        m_powerOff = false;
        startSchedule(true);
    } else if (m_offline.scheduled && m_memory->mayReschedule() && !wantsSchedule()) {
        m_byUser = false;
        startUnschedule(true);
    } else {
        rest();
    }
}

void UpdateController::rest()
{
    if (std::exchange(m_keepError, false)) {
        Q_EMIT stateChanged();
    } else {
        restingState();
    }
}

bool UpdateController::shouldDownload() const
{
    return !m_updates.isEmpty() && !m_offline.staged && m_options.autoDownload && waitsForRestart()
        && m_memory->pausedUntil() <= QDateTime::currentDateTime();
}

bool UpdateController::isDue() const
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime last = m_memory->lastChecked();
    // A time in the future means that the clock was changed.
    return !last.isValid() || last > now || last.addSecs(qint64(m_options.checkIntervalHours) * 3600) <= now;
}

/// Whether to look for security updates before the next full check.
bool UpdateController::isSecurityDue() const
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime last = m_memory->securityChecked();
    return m_options.dailySecurityChecks && (!last.isValid() || last > now || last.addDays(1) <= now);
}

UpdateBackend::Scope UpdateController::lastScope() const
{
    return m_memory->securityOnly() ? UpdateBackend::Scope::Security : UpdateBackend::Scope::Everything;
}

void UpdateController::checkIfDue()
{
    if (busy() || !m_offline.upgradeTo.isEmpty() || m_abilities.problem != SystemAbilities::None || m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        return;
    }
    m_scheduleRefused = false; // another try, now and then
    if (m_state == Paused || m_state == RestartToInstall) {
        settle();
        if (busy()) {
            return;
        }
    }
    if (m_verifyInstall) {
        startCheck(false, true, lastScope()); // the last try failed
    } else if (isDue()) {
        startCheck(false, true, UpdateBackend::Scope::Everything);
    } else if (isSecurityDue()) {
        // Do not take back updates that the user already knows about.
        startCheck(false, true, m_updates.isEmpty() ? UpdateBackend::Scope::Security : lastScope());
    }
}

/// Whatever another program installs or prepares can replace our preparations.
void UpdateController::onChangedElsewhere()
{
    if (busy()) {
        m_lookAgain.start(); // the answers would soon be out of date again
    } else if (m_timer.isActive() && m_memory->pausedUntil() <= QDateTime::currentDateTime()) {
        begin(Operation::Recheck);
        m_backend->queryOfflineStatus();
    }
}

void UpdateController::startCheck(bool byUser, bool refresh, UpdateBackend::Scope scope)
{
    m_checkScope = scope;
    m_byUser = byUser;
    m_refreshed = refresh;
    // Newer updates may take the place of what we have scheduled, but not of
    // what another program has.
    m_followsChange = false;
    m_replacing = refresh && m_offline.scheduled && m_memory->mayReschedule();
    begin(Operation::Check);
    m_backend->check(refresh, scope, m_replacing);
}

void UpdateController::startSchedule(bool automatic)
{
    m_automatic = automatic;
    begin(Operation::Schedule);
    // Without a password prompt, unless the user is waiting for this.
    m_backend->schedule(m_powerOff ? UpdateBackend::AfterInstall::PowerOff : UpdateBackend::AfterInstall::Restart, m_byUser);
}

void UpdateController::startUnschedule(bool automatic)
{
    m_automatic = automatic;
    begin(Operation::Unschedule);
    m_backend->unschedule(m_byUser);
}

void UpdateController::startStage(bool byUser)
{
    m_byUser = byUser;
    begin(Operation::Stage);
    setProgress(0);
    setState(Downloading);
    m_backend->stage(byUser);
}

/// Whether the status is about an upgrade of the system, which leaves nothing else to do.
bool UpdateController::handleUpgradeStatus(Operation operation, const OfflineStatus &status)
{
    const QString scheduledIn = m_memory->upgradeInBoot();
    if (!scheduledIn.isEmpty() && !status.upgradeScheduled) {
        const QString version = m_memory->upgradeVersion();
        m_memory->setUpgrade({}, {});
        if (operation == Operation::Status && scheduledIn != bootId()) {
            // The restart is over. A failed one leaves the preparations behind.
            const bool arrived = AppStream::Utils::vercmpSimple(m_systemVersion, version) >= 0;
            m_backend->forgetLastInstall();
            if (arrived && status.lastInstall != OfflineStatus::Failed) {
                m_memory->setFailureReport({});
                Q_EMIT updatesInstalled(UpgradedSystem);
            } else {
                m_offline = status;
                m_error = arrived ? tr("The system was upgraded to version %1, but not without problems.").arg(version)
                                  : tr("The system was not upgraded to version %1 during the last restart.").arg(version);
                m_upgradeProblem = status.lastError;
                m_upgradeVersion = version;
                begin(Operation::ClearFailedUpgrade);
                m_backend->cancelUpgrade(false);
                return true;
            }
        }
    }
    if (!status.upgradeTo.isEmpty()) {
        if (status.upgradeTo != m_offline.upgradeTo) {
            m_upgradeChanges.clear(); // from before the last login, or from another program
        }
        m_offline = status;
        m_updates.clear();
        restingState();
        return true;
    }
    if (operation == Operation::Recheck && !m_offline.upgradeTo.isEmpty()) {
        // Another program has cancelled it.
        m_offline = {};
        m_upgradeChanges.clear();
        startCheck(false, false, lastScope());
        return true;
    }
    return false;
}

void UpdateController::onOfflineStatus(const OfflineStatus &status)
{
    const Operation operation = std::exchange(m_operation, Operation::None);
    if (handleUpgradeStatus(operation, status)) {
        return;
    }
    if (operation == Operation::Recheck) {
        const bool unchanged = status.staged && (m_offline.staged || m_offline.scheduled);
        if (status.scheduled || unchanged) {
            if (!status.scheduled) {
                m_memory->setScheduledInBoot({});
                if (m_offline.scheduled) {
                    // Installing something drops the downloads as well. This was cancelled on purpose.
                    m_memory->setSkippedInBoot(bootId());
                }
            } else if (!status.staged) {
                m_memory->setMayReschedule(false); // something else than what we had prepared
            }
            m_offline.scheduled = status.scheduled;
            settle(true); // the options may have changed meanwhile
            return;
        }
        m_offline = {};
        m_memory->setScheduledInBoot({});
        startCheck(false, false, lastScope());
        m_followsChange = true;
        return;
    }
    m_offline = status;

    const QString scheduledIn = m_memory->scheduledInBoot();
    m_verifyInstall = !scheduledIn.isEmpty() && scheduledIn != bootId() && !status.scheduled;
    // Other programs report the results of what they have scheduled themselves.
    if (m_verifyInstall && status.lastInstall != OfflineStatus::Unknown) {
        m_verifyInstall = false;
        m_memory->setScheduledInBoot({});
        m_backend->forgetLastInstall();
        m_memory->setFailedFingerprint(status.lastInstall == OfflineStatus::Failed ? m_memory->stagedFingerprint() : QString());
        m_memory->setStagedFingerprint({});
        if (status.lastInstall == OfflineStatus::Failed) {
            m_offline = {};
            m_error = tr("The updates were not installed completely during the last restart.");
            explain(status.lastError, FailureContext::InstallDuringRestart, m_memory->stagedUpdates());
            return;
        }
        m_memory->setFailureReport({});
        Q_EMIT updatesInstalled(InstalledOffline);
    }
    if (status.staged || m_verifyInstall) {
        // Looking for updates again tells whether the prepared ones are still the
        // right ones, or whether they were installed.
        startCheck(false, m_verifyInstall || isDue(), lastScope());
        return;
    }
    if (m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        restingState();
        return;
    }
    // Updates found in an earlier session may still be waiting, so look even
    // if no check is due. The metadata on disk is good enough for that.
    const bool due = isDue();
    startCheck(false, due, due ? UpdateBackend::Scope::Everything : lastScope());
}

void UpdateController::onChecked(const QList<PendingUpdate> &updates, bool staged)
{
    m_operation = Operation::None;
    const QString upgrade = std::exchange(m_upgradeWanted, {});
    m_updates = updates;
    m_known = true;
    judgeUpdates();
    const bool securityOnly = m_checkScope == UpdateBackend::Scope::Security;
    m_memory->setSecurityOnly(securityOnly);
    if (m_refreshed) {
        m_memory->setSecurityChecked(QDateTime::currentDateTime());
        if (!securityOnly) {
            m_memory->setLastChecked(QDateTime::currentDateTime());
        }
    }

    if (m_verifyInstall) {
        m_verifyInstall = false;
        m_memory->setScheduledInBoot({});
        if (m_memory->stagedFingerprint() == fingerprint()) {
            m_memory->setFailedFingerprint(fingerprint());
            m_error = tr("The updates were not installed during the last restart.");
            explain({}, FailureContext::InstallDuringRestart, m_updates);
            return;
        }
        m_memory->setStagedFingerprint({});
        m_memory->setFailureReport({});
        Q_EMIT updatesInstalled(InstalledOffline);
    }

    if (std::exchange(m_replacing, false)) {
        m_offline.scheduled = false; // refreshing cancelled it
        m_memory->setScheduledInBoot({});
    }
    if (m_offline.scheduled) {
        settle();
        return;
    }
    m_offline.staged = staged;
    if (staged) {
        rememberStaged(); // another program may have prepared them
    } else {
        m_stagedByUser = false;
    }

    if (!upgrade.isEmpty() && m_updates.isEmpty()) {
        m_upgradeVersion = upgrade;
        begin(Operation::PrepareUpgrade);
        setProgress(0);
        setState(Downloading);
        m_backend->prepareUpgrade(upgrade);
        return;
    }
    if (std::exchange(m_followsChange, false) && m_state == Error) {
        // Often the echo of what has just failed. The user should get to read about it.
        settle(true);
    } else if (shouldDownload()) {
        startStage(m_byUser);
    } else {
        settle();
    }
}

/// Remembers what has to be restarted because these are installed.
void UpdateController::addLeftovers(const QList<PendingUpdate> &installed)
{
    const auto need = RestartPackages::neededAfter(installed, m_options.restartPackages);
    m_leftovers.system |= need == PendingUpdate::Restart::System;
    m_leftovers.session |= need == PendingUpdate::Restart::Session;
    m_leftovers.programs.clear();
    for (const PendingUpdate &update : installed) {
        if (update.restart == PendingUpdate::Restart::Application) {
            m_leftovers.programs.append(update.name);
        }
    }
    if (m_leftovers.system) {
        m_memory->setRestartNeededInBoot(bootId());
    }
    if (m_leftovers.session) {
        m_memory->setLogOutNeededInSession(sessionId());
    }
}

void UpdateController::onInstalled()
{
    addLeftovers(m_updates);
    m_updates.clear();
    m_memory->setFailureReport({});
    // Installing makes an earlier offline preparation unusable.
    m_offline = {};
    m_memory->setStagedFingerprint({});
    m_memory->setScheduledInBoot({});
    m_stagedByUser = false;
    begin(Operation::Programs);
    Q_EMIT installedLive();
    m_backend->findOutdatedPrograms();
}

void UpdateController::onOutdatedPrograms(const QStringList &names)
{
    m_operation = Operation::None;
    for (const QString &name : names) {
        if (!m_leftovers.programs.contains(name)) {
            m_leftovers.programs.append(name);
        }
    }
    restingState();
    if (m_state == UpToDate) {
        Q_EMIT updatesInstalled(InstalledNothingToRestart);
    }
}

void UpdateController::onFailed(const QString &message)
{
    const Operation failed = m_operation;
    m_operation = Operation::None;
    m_upgradeWanted.clear();
    if (failed == Operation::ClearFailedUpgrade) {
        // Tried again when the user cancels it, or prepares it anew.
        qWarning("Could not clear the failed upgrade: %s", qUtf8Printable(message));
        explainFailedUpgrade();
        return;
    }
    if (m_automatic && (failed == Operation::Schedule || failed == Operation::Unschedule)) {
        // The user did not ask for this, and can still choose what to do.
        qWarning("Could not change what the next restart does: %s", qUtf8Printable(message));
        m_scheduleRefused = true;
        if (failed == Operation::Unschedule) {
            m_memory->setMayReschedule(false);
        }
        rest();
        return;
    }
    if (failed == Operation::Check && std::exchange(m_replacing, false)) {
        // It may have been cancelled before this went wrong. Find out, and schedule it again.
        m_offline.scheduled = false;
        m_offline.staged = true;
        if (!m_byUser) {
            qWarning("Background check failed: %s", qUtf8Printable(message));
        } else {
            m_error = message;
            m_report = FailureReport::text(message, {.task = FailureContext::Check, .since = m_begun}, {});
            setState(Error);
        }
        begin(Operation::Recheck);
        m_backend->queryOfflineStatus();
        return;
    }
    if (failed == Operation::Recheck || (failed == Operation::Check && !m_byUser)) {
        // Often just a missing network connection. Try again at the next tick
        // instead of alarming the user.
        qWarning("Background check failed: %s", qUtf8Printable(message));
        restingState();
        return;
    }
    m_error.clear();
    switch (failed) {
    case Operation::Stage:
        m_error = tr("The updates could not be downloaded.");
        explain(message, FailureContext::Download);
        break;
    case Operation::Install:
        m_error = tr("The updates could not be installed.");
        explain(message, FailureContext::Install, m_updates);
        break;
    case Operation::PrepareUpgrade:
        m_error = tr("The new version of the system could not be downloaded.");
        explain(message, FailureContext::DownloadUpgrade);
        break;
    case Operation::CancelUpgrade:
        m_offline.upgradeScheduled = false;
        m_memory->setUpgrade({}, {});
        m_error = tr("The upgrade could not be cancelled completely.");
        explain(message, FailureContext::Schedule);
        break;
    case Operation::ScheduleUpgrade:
    case Operation::Schedule:
    case Operation::Unschedule:
        explain(message, FailureContext::Schedule);
        break;
    default:
        explain(message, FailureContext::Check);
        break;
    }
}

/// Finds out more before showing the error. m_error may already say what is wrong for the user.
void UpdateController::explain(const QString &message, FailureContext::Task task, const QList<PendingUpdate> &attempted)
{
    if (!message.isEmpty()) {
        m_error += (m_error.isEmpty() ? QString() : u"\n"_s) + message;
    }
    m_failure = {.task = task, .since = m_begun, .attempted = attempted};
    if (task == FailureContext::DownloadUpgrade || task == FailureContext::UpgradeDuringRestart) {
        m_failure.version = m_upgradeVersion;
    }
    begin(Operation::Investigate);
    m_backend->investigate(m_failure);
}

void UpdateController::onInvestigated(const FailureFacts &facts)
{
    if (m_operation != Operation::Investigate) {
        return;
    }
    m_operation = Operation::None;
    const QString report = FailureReport::text(m_error, m_failure, facts);
    const QString summary = FailureReport::summary(m_failure, facts);
    if (!summary.isEmpty()) {
        m_error += u'\n' + summary;
    }
    if (m_failure.attempted.isEmpty() && m_failure.task != FailureContext::UpgradeDuringRestart) {
        m_report = report;
    } else {
        m_report.clear();
        m_memory->setFailureReport(report);
    }
    if (!m_failure.attempted.isEmpty() && facts.installedKnown) {
        const auto outcome = FailureReport::outcome(m_failure.attempted, facts);
        m_updates = outcome.missing;
        judgeUpdates();
        if (m_failure.task == FailureContext::Install) {
            addLeftovers(outcome.done);
        } else if (!m_updates.isEmpty()) {
            m_memory->setFailedFingerprint(fingerprint()); // the next restart should not try only these again
        }
    }
    setState(Error);
}

void UpdateController::rememberStaged()
{
    m_memory->setStagedFingerprint(fingerprint());
    m_memory->setStagedUpdates(m_updates);
}

QString UpdateController::fingerprint() const
{
    QStringList lines;
    for (const PendingUpdate &update : m_updates) {
        lines.append(update.action + u' ' + update.name + u' ' + update.version + u' ' + update.arch);
    }
    lines.sort();
    return QString::fromLatin1(QCryptographicHash::hash(lines.join(u'\n').toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString UpdateController::bootId()
{
    QFile file(u"/proc/sys/kernel/random/boot_id"_s);
    return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll()).trimmed() : QString();
}

/// Different for each login; empty if unknown.
QString UpdateController::sessionId()
{
    const QString session = qEnvironmentVariable("XDG_SESSION_ID");
    return session.isEmpty() ? QString() : bootId() + u' ' + session;
}
