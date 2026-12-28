// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "systemabilities.h"
#include "updatebackend.h"
#include "updatememory.h"
#include "updateoptions.h"

#include <QTimer>

/// Decides what happens when, and which state the user sees.
class UpdateController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    Q_PROPERTY(bool scheduled READ scheduled NOTIFY stateChanged)
    Q_PROPERTY(int progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(int updateCount READ updateCount NOTIFY stateChanged)
    Q_PROPERTY(int securityCount READ securityCount NOTIFY stateChanged)
    Q_PROPERTY(QVariantList updates READ updates NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(QString failureReport READ failureReport NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastChecked READ lastChecked NOTIFY stateChanged)
    Q_PROPERTY(QDateTime pausedUntil READ pausedUntil NOTIFY stateChanged)
public:
    enum State {
        UpToDate,
        UpdatesAvailable,
        Downloading,
        RestartToInstall, ///< the updates are downloaded and wait for a restart
        RestartToUpgrade, ///< a new version of the whole system is downloaded
        Paused,
        Disabled, ///< the user has turned everything off
        Error,
    };
    Q_ENUM(State)

    enum Outcome {
        InstalledOffline,
        UpgradedSystem,
    };
    Q_ENUM(Outcome)

    /// Neither the backend nor the memory is owned.
    UpdateController(UpdateBackend *backend, UpdateMemory *memory, QObject *parent = nullptr);

    /// May be called at any time; takes effect at once.
    void setOptions(const UpdateOptions &options);

    /// To be called before start().
    void setAbilities(const SystemAbilities &abilities);
    /// The version of the distribution, if it is not the one in /etc/os-release.
    void setSystemVersion(const QString &version);

    /// Picks up where the last session stopped and starts the regular checks.
    void start();

    State state() const;
    bool busy() const;
    bool checking() const;
    /// Busy, but only with finding something out.
    bool reading() const;
    bool scheduled() const;
    int progress() const;
    int updateCount() const;
    /// The updates came out before the next check is due, so nothing happens with them until then.
    bool waiting() const;
    /// When the next check is due. Invalid if that is after a restart.
    QDateTime nextCheck() const;
    /// How many of the updates fix security problems.
    int securityCount() const;
    QVariantList updates() const;
    QString errorText() const;
    /// All about the error, or else about the last install that failed; may be empty.
    QString failureReport() const;
    /// The error is about looking for updates, so the updates are those of an earlier check.
    bool checkFailed() const;
    QDateTime lastChecked() const;
    QDateTime pausedUntil() const;

    /// The user said "not this time": an ordinary restart will not install the updates.
    bool skipsNextRestart() const;
    /// False until a check has succeeded.
    bool updatesKnown() const;

    /// Whether this system can upgrade itself to a new version at all.
    bool canUpgradeSystem() const;
    /// Whether it can do so now. Ordinary updates come first.
    bool readyToUpgradeSystem() const;
    /// The version that is being downloaded or waits for a restart; empty otherwise.
    QString upgradeVersion() const;
    /// Whether the next restart upgrades the system.
    bool upgradeScheduled() const;
    /// Where packages come from. Empty until known.
    QStringList repositories() const;

    /// Whether this system can install updates at all. If not, this only tells about them.
    bool canInstallDuringRestart() const;

    // For the user, unless `unattended`: these may lead to a password prompt.
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void download();
    Q_INVOKABLE void installAtNextRestart(bool thenPowerOff = false, bool unattended = false);
    Q_INVOKABLE void cancelInstallAtNextRestart();
    /// These are only ever for the user. Upgrading the system never starts by itself.
    Q_INVOKABLE void downloadUpgrade(const QString &version);
    Q_INVOKABLE void upgradeAtNextRestart();
    Q_INVOKABLE void cancelUpgrade();
    Q_INVOKABLE void pause(int days);
    Q_INVOKABLE void resume();

Q_SIGNALS:
    void stateChanged();
    void progressChanged();
    /// The offline install is scheduled as installAtNextRestart() asked.
    void readyToRestart(bool thenPowerOff);
    /// Good news worth a notification.
    void updatesInstalled(UpdateController::Outcome outcome);

private:
    enum class Operation {
        None,
        Status,
        Recheck,
        Check,
        Stage,
        Schedule,
        Unschedule,
        Investigate,
        PrepareUpgrade,
        ScheduleUpgrade,
        CancelUpgrade,
        ClearFailedUpgrade,
    };

    void begin(Operation operation);
    void setState(State state);
    void setProgress(int percent);
    void restingState();
    void rest();
    void settle(bool keepError = false);
    bool wantsSchedule() const;
    bool shouldDownload() const;
    void checkIfDue();
    bool isDue() const;
    /// `reason` is for the log.
    void startCheck(bool byUser, bool refresh, const char *reason);
    void rememberCheck();
    qsizetype countEarly() const;
    void keepPrepared();
    void startStage(bool byUser);
    void startSchedule(bool automatic);
    void startUnschedule(bool automatic);

    void onOfflineStatus(const OfflineStatus &status);
    bool handleUpgradeStatus(Operation operation, const OfflineStatus &status);
    void onUpgradePrepared(const QList<PendingUpdate> &changes);
    void onUpgradeCancelled();
    void explainFailedUpgrade();
    void onChecked(const QList<PendingUpdate> &updates, UpdateBackend::Prepared prepared);
    void onChangedElsewhere();
    void onInvestigated(const FailureFacts &facts);
    void onFailed(const QString &message);

    void explain(const QString &message, FailureContext::Task task, const QList<PendingUpdate> &attempted = {});
    void rememberStaged();
    bool scheduledByUs() const;

    QString problemText() const;
    static QString identity(const PendingUpdate &update);
    QStringList identities() const;
    QString fingerprint() const;
    static QString bootId();

    UpdateBackend *const m_backend;
    UpdateMemory *const m_memory;
    UpdateOptions m_options;
    SystemAbilities m_abilities;
    QTimer m_timer;
    QTimer m_lookAgain;
    Operation m_operation = Operation::None;
    State m_state = UpToDate;
    QList<PendingUpdate> m_updates;
    bool m_waiting = false; // until the next check, with m_updates
    OfflineStatus m_offline;
    QString m_error;
    QString m_report; // about m_error, unless the memory has it
    bool m_repositoriesRead = false; // in the current check
    bool m_onlyLookFailed = false; // the last check failed, but not before that
    FailureContext m_failure;
    QString m_systemVersion;
    QString m_upgradeWanted; // the version to download if the running check finds no updates
    QString m_upgradeVersion; // being downloaded, or the one that failed
    QString m_upgradeProblem; // what the package manager said
    QList<PendingUpdate> m_upgradeChanges;
    QStringList m_repositories;
    QDateTime m_begun; // when the running operation did
    int m_progress = 0;
    bool m_byUser = false;
    bool m_refreshed = false; // whether the running check looks beyond the metadata on disk
    bool m_replacing = false; // whether the running check may cancel what is scheduled
    bool m_powerOff = false;
    bool m_automatic = false; // whether scheduling is our idea rather than the user's
    bool m_scheduleRefused = false; // did not work without the user
    bool m_keepError = false;
    bool m_followsChange = false; // whether the running check is only about what another program did
    bool m_known = false;
    bool m_verifyInstall = false; // an offline install should have run; find out if it did
};
