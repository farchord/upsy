// SPDX-License-Identifier: GPL-2.0-or-later
#include "updatecontroller.h"

#include "failurereport.h"

#include <AppStreamQt/utils.h>

#include <QCryptographicHash>
#include <QFile>
#include <QSet>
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
    connect(backend, &UpdateBackend::failed, this, &UpdateController::onFailed);
    connect(backend, &UpdateBackend::refreshed, this, [this] {
        m_repositoriesRead = true;
    });
    connect(backend, &UpdateBackend::changedElsewhere, this, &UpdateController::onChangedElsewhere);
    connect(backend, &UpdateBackend::investigated, this, &UpdateController::onInvestigated);
    connect(backend, &UpdateBackend::progress, this, &UpdateController::setProgress);
    connect(backend, &UpdateBackend::staged, this, [this] {
        m_operation = Operation::None;
        m_offline = {};
        m_offline.staged = true;
        rememberStaged();
        if (std::exchange(m_waiting, false)) {
            // The user wanted these now, which is as good as a check.
            rememberCheck();
        }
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
            settle();
            if (!busy()) {
                Q_EMIT readyToRestart(false);
            }
            return;
        }
        m_offline.scheduled = true;
        m_memory->setScheduledInBoot(bootId());
        m_memory->setMayReschedule(m_automatic || m_options.mode != UpdateOptions::Passive);
        if (m_automatic || !m_options.enabled) {
            settle(m_keepError); // the options may have changed meanwhile
            return;
        }
        rest();
        Q_EMIT readyToRestart(m_powerOff);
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
}

void UpdateController::setOptions(const UpdateOptions &options)
{
    const bool wasEnabled = m_options.enabled;
    m_options = options;
    m_scheduleRefused = false;
    if (busy() || !m_timer.isActive()) {
        return; // looked at again when the running operation ends
    }
    if (options.enabled && !wasEnabled) {
        start();
        return;
    }
    if (shouldDownload()) {
        startStage(false);
        return;
    }
    if (m_state == UpdatesAvailable || m_state == RestartToInstall || m_waiting || !options.enabled) {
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
    m_scheduleRefused = false;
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

bool UpdateController::waiting() const
{
    return m_waiting;
}

int UpdateController::securityCount() const
{
    return int(std::ranges::count(m_updates, true, &PendingUpdate::security));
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
            {u"security"_s, update.security},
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

bool UpdateController::checkFailed() const
{
    return m_state == Error && m_failure.task == FailureContext::Check;
}

QDateTime UpdateController::lastChecked() const
{
    return m_memory->lastChecked();
}

QDateTime UpdateController::pausedUntil() const
{
    return m_memory->pausedUntil();
}

bool UpdateController::skipsNextRestart() const
{
    return !m_offline.scheduled && !bootId().isEmpty() && m_memory->skippedInBoot() == bootId();
}

bool UpdateController::updatesKnown() const
{
    return m_known;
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
    return m_state == UpToDate || (m_state == Error && !m_offline.scheduled);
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
    // The last check may have been a while ago, and ordinary updates come first.
    startCheck(true, true, "the user wants to upgrade the system");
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
        startCheck(false, false, "an upgrade of the system was cancelled");
    }
}

void UpdateController::explainFailedUpgrade()
{
    explain(m_upgradeProblem, FailureContext::UpgradeDuringRestart);
}

void UpdateController::checkNow()
{
    if (!m_options.enabled) {
        return;
    }
    if (!busy() && !m_offline.upgradeTo.isEmpty()) {
        // Looking for updates would find those for the new version.
        begin(Operation::Recheck);
        m_backend->queryOfflineStatus();
    } else if (!busy() && m_abilities.problem == SystemAbilities::None) {
        startCheck(true, true, "the user asked for it");
    }
}

void UpdateController::download()
{
    if (!busy() && !m_updates.isEmpty() && m_abilities.installDuringRestart) {
        startStage(true);
    }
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
        // Shown even while paused or turned off: the next restart will install something.
        setState(RestartToInstall);
    } else if (!m_offline.upgradeTo.isEmpty() && (m_options.enabled || m_offline.upgradeScheduled)) {
        setState(RestartToUpgrade);
    } else if (!m_options.enabled) {
        m_updates.clear(); // found again when the user turns this on
        m_waiting = false;
        setState(Disabled);
    } else if (m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        setState(Paused);
    } else if (m_offline.staged) {
        setState(RestartToInstall);
    } else if (!m_updates.isEmpty() && !m_waiting) {
        setState(UpdatesAvailable);
    } else {
        setState(UpToDate);
    }
}

/// Whether an ordinary restart should install the updates, once they are downloaded.
bool UpdateController::wantsSchedule() const
{
    return m_options.enabled && m_options.mode != UpdateOptions::Passive && m_memory->pausedUntil() <= QDateTime::currentDateTime()
        && m_memory->skippedInBoot() != bootId()
        // Trying the same again at every restart would only cost the user time.
        && (m_updates.isEmpty() || m_memory->failedFingerprint() != fingerprint());
}

/// Whether the install during the next restart is Upsy's doing, and not another program's.
bool UpdateController::scheduledByUs() const
{
    return !bootId().isEmpty() && m_memory->scheduledInBoot() == bootId();
}

/// Makes the next restart install the updates or not, as the options ask for, and then rests.
void UpdateController::settle(bool keepError)
{
    m_keepError = keepError && m_state == Error;
    if (!m_options.enabled && m_offline.upgradeScheduled && m_memory->upgradeInBoot() == bootId() && !m_scheduleRefused) {
        begin(Operation::CancelUpgrade);
        m_backend->cancelUpgrade(false);
    } else if (!m_offline.upgradeTo.isEmpty()) {
        rest();
    } else if (!m_offline.scheduled && m_offline.staged && wantsSchedule() && !m_scheduleRefused) {
        m_byUser = false;
        m_powerOff = false;
        startSchedule(true);
    } else if (m_offline.scheduled && !m_scheduleRefused && scheduledByUs() && (!m_options.enabled || (m_memory->mayReschedule() && !wantsSchedule()))) {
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
    return !m_updates.isEmpty() && !m_waiting && !m_offline.staged && m_options.enabled && m_options.mode != UpdateOptions::Passive
        && m_abilities.installDuringRestart && m_memory->pausedUntil() <= QDateTime::currentDateTime();
}

bool UpdateController::isDue() const
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime last = m_memory->lastChecked();
    // A time in the future means that the clock was changed.
    if (!last.isValid() || last > now) {
        return true;
    }
    if (m_options.checkFrequency == UpdateOptions::EachRestart) {
        return m_memory->checkedInBoot() != bootId();
    }
    return nextCheck() <= now;
}

QDateTime UpdateController::nextCheck() const
{
    const QDateTime last = m_memory->lastChecked();
    switch (m_options.checkFrequency) {
    case UpdateOptions::EachRestart:
        break;
    case UpdateOptions::Daily:
        return last.addDays(1);
    case UpdateOptions::Weekly:
        return last.addDays(7);
    case UpdateOptions::Monthly:
        return last.addMonths(1);
    }
    return {};
}

void UpdateController::checkIfDue()
{
    if (busy() || m_abilities.problem != SystemAbilities::None) {
        return;
    }
    if (!m_options.enabled) {
        m_scheduleRefused = false;
        settle();
        return;
    }
    if (!m_offline.upgradeTo.isEmpty() || m_memory->pausedUntil() > QDateTime::currentDateTime()) {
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
        startCheck(false, isDue(), "it is not known yet whether the last install worked");
    } else if (isDue()) {
        startCheck(false, true, "the regular check is due");
    } else if (m_waiting) {
        Q_EMIT stateChanged(); // there is less time left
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

void UpdateController::startCheck(bool byUser, bool refresh, const char *reason)
{
    if (!m_options.enabled) {
        settle();
        return;
    }
    qInfo("Looking for updates %s, because %s.", refresh ? "online" : "among what PackageKit already knows", reason);
    m_byUser = byUser;
    m_refreshed = refresh;
    // Newer updates may take the place of what we have scheduled, but not of
    // what another program has.
    m_followsChange = false;
    m_repositoriesRead = false;
    m_replacing = refresh && m_offline.scheduled && m_memory->mayReschedule() && scheduledByUs();
    begin(Operation::Check);
    m_backend->check(refresh, m_replacing, byUser);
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
        m_waiting = false;
        restingState();
        return true;
    }
    if (operation == Operation::Recheck && !m_offline.upgradeTo.isEmpty()) {
        // Another program has cancelled it.
        m_offline = {};
        m_upgradeChanges.clear();
        startCheck(false, false, "another program has cancelled the upgrade of the system");
        return true;
    }
    return false;
}

void UpdateController::onOfflineStatus(const OfflineStatus &status)
{
    const Operation operation = std::exchange(m_operation, Operation::None);
    if (handleUpgradeStatus(operation, status)) {
        if (!m_options.enabled && !busy()) {
            settle();
        }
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
                // Something else than what we had prepared.
                m_memory->setMayReschedule(false);
                m_memory->setScheduledInBoot({});
            }
            m_offline.scheduled = status.scheduled;
            settle(true); // the options may have changed meanwhile
            return;
        }
        m_offline = {};
        m_memory->setScheduledInBoot({});
        startCheck(false, false, "another program may have changed something");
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
    if (!m_options.enabled) {
        settle();
        return;
    }
    if (status.staged || m_verifyInstall) {
        // Looking for updates again tells whether the prepared ones are still the
        // right ones, or whether they were installed.
        startCheck(false, isDue(), m_verifyInstall ? "it is not known yet whether the last install worked" : "Upsy has started and updates are prepared");
        return;
    }
    if (m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        restingState();
        return;
    }
    // Updates found in an earlier session may still be waiting, so look even
    // if no check is due. The metadata on disk is good enough for that.
    const bool due = isDue();
    startCheck(false, due, due ? "the regular check is due" : "Upsy has started");
}

/// Takes the updates of this check as the ones that the user should hear about now.
void UpdateController::rememberCheck()
{
    m_memory->setLastChecked(QDateTime::currentDateTime());
    m_memory->setCheckedInBoot(bootId());
    m_memory->setKnownUpdates(identities(m_updates));
}

/// How many of the updates came out after the last real check. PackageKit
/// renews its lists whenever it likes, so that can happen at any time.
qsizetype UpdateController::countEarly()
{
    if (!m_memory->lastChecked().isValid()) {
        return 0; // there is no next check to wait for
    }
    auto known = m_memory->knownUpdates();
    if (!known) {
        // The last check was one of an older version of this program. What it has
        // prepared is sure to be from then; anything else can wait for the next check.
        known = m_offline.staged || m_offline.scheduled ? identities(m_memory->stagedUpdates()) : QStringList();
        m_memory->setKnownUpdates(*known);
    }
    const QStringList found = identities(m_updates);
    const QSet<QString> old(known->cbegin(), known->cend());
    return std::ranges::count_if(found, [&old](const QString &update) {
        return !old.contains(update);
    });
}

/// Sticks to what is prepared for the next restart, although there are newer updates.
void UpdateController::keepPrepared()
{
    QList<PendingUpdate> prepared = m_memory->stagedUpdates();
    if (prepared.isEmpty()) {
        return;
    }
    // Only a new check knows all about them.
    for (PendingUpdate &update : prepared) {
        const auto newer = std::ranges::find_if(m_updates, [&update](const PendingUpdate &other) {
            return other.name == update.name && other.arch == update.arch;
        });
        if (newer != m_updates.cend()) {
            update.description = newer->description;
            update.repository = newer->repository;
        }
    }
    m_updates = prepared;
}

void UpdateController::onChecked(const QList<PendingUpdate> &updates, UpdateBackend::Prepared prepared)
{
    m_operation = Operation::None;
    const QString upgrade = std::exchange(m_upgradeWanted, {});
    m_updates = updates;
    m_known = true;
    m_waiting = false;
    const bool followsChange = std::exchange(m_followsChange, false);
    // If the repositories were read before the last check failed, this has completed it.
    const bool completes = followsChange && checkFailed() && std::exchange(m_onlyLookFailed, false);
    if (m_refreshed || completes) {
        rememberCheck();
    }
    const qsizetype early = countEarly();

    if (m_verifyInstall) {
        m_verifyInstall = false;
        m_memory->setScheduledInBoot({});
        // There can be newer ones as well by now.
        const QStringList attempted = identities(m_memory->stagedUpdates());
        const QStringList found = identities(m_updates);
        const bool allLeft = !attempted.isEmpty() && std::ranges::all_of(attempted, [&found](const QString &update) {
            return found.contains(update);
        });
        if (allLeft || m_memory->stagedFingerprint() == fingerprint()) {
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
    if (early > 0 && prepared == UpdateBackend::Prepared::Earlier) {
        qInfo("There are newer updates than the prepared ones. They wait for the next check.");
        keepPrepared();
        m_offline.staged = true;
        settle(followsChange);
        return;
    }
    if (m_offline.scheduled) {
        settle();
        return;
    }
    m_offline.staged = prepared == UpdateBackend::Prepared::These;
    // If the user knows of some already, the others come along: they cannot be told apart when installing.
    if (early > 0 && early == m_updates.size()) {
        qInfo("Found %lld updates before the next check is due. They wait until then.", qlonglong(m_updates.size()));
        m_waiting = true;
        m_offline.staged = false; // if they are, that was another program's idea
        settle(followsChange);
        return;
    }
    if (m_offline.staged) {
        rememberStaged(); // another program may have prepared them
    }

    if (!upgrade.isEmpty() && m_updates.isEmpty() && m_options.enabled) {
        m_upgradeVersion = upgrade;
        begin(Operation::PrepareUpgrade);
        setProgress(0);
        setState(Downloading);
        m_backend->prepareUpgrade(upgrade);
        return;
    }
    if (completes) {
        restingState();
    }
    if (followsChange && m_state == Error) {
        // Often the echo of what has just failed. The user should get to read about it.
        settle(true);
    } else if (shouldDownload()) {
        startStage(m_byUser);
    } else {
        settle();
    }
}

void UpdateController::onFailed(const QString &message)
{
    const Operation failed = m_operation;
    m_onlyLookFailed = failed == Operation::Check && m_repositoriesRead;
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
            m_failure = {.task = FailureContext::Check, .since = m_begun};
            m_report = FailureReport::text(message, m_failure, {});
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
    case Operation::PrepareUpgrade:
        m_error = tr("The new version of the system could not be downloaded.");
        explain(message, FailureContext::DownloadUpgrade);
        break;
    case Operation::CancelUpgrade:
        m_scheduleRefused = true; // not again at once, if nobody asked for this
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
        if (!m_updates.isEmpty()) {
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

/// Everything that tells them apart.
QStringList UpdateController::identities(const QList<PendingUpdate> &updates)
{
    QStringList result;
    result.reserve(updates.size());
    for (const PendingUpdate &update : updates) {
        result.append(update.action + u' ' + update.name + u' ' + update.version + u' ' + update.arch);
    }
    return result;
}

QString UpdateController::fingerprint() const
{
    QStringList lines = identities(m_updates);
    lines.sort();
    return QString::fromLatin1(QCryptographicHash::hash(lines.join(u'\n').toUtf8(), QCryptographicHash::Sha256).toHex());
}

QString UpdateController::bootId()
{
    QFile file(u"/proc/sys/kernel/random/boot_id"_s);
    return file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll()).trimmed() : QString();
}

