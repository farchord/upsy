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
    Q_PROPERTY(QVariantList updates READ updates NOTIFY stateChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(QString failureReport READ failureReport NOTIFY stateChanged)
    Q_PROPERTY(bool logOutNeeded READ logOutNeeded NOTIFY stateChanged)
    Q_PROPERTY(QStringList programsToRestart READ programsToRestart NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastChecked READ lastChecked NOTIFY stateChanged)
    Q_PROPERTY(QDateTime pausedUntil READ pausedUntil NOTIFY stateChanged)
public:
    enum State {
        UpToDate,
        UpdatesAvailable,
        Downloading,
        Installing,
        RestartToInstall, ///< offline updates are waiting for a restart
        RestartToFinish, ///< installed, but the running system still uses old files
        AppsNeedRestart, ///< installed, only the session or some programs need restarting
        Paused,
        Error,
    };
    Q_ENUM(State)

    enum Outcome {
        InstalledNothingToRestart,
        InstalledOffline,
    };
    Q_ENUM(Outcome)

    /// Neither the backend nor the memory is owned.
    UpdateController(UpdateBackend *backend, UpdateMemory *memory, QObject *parent = nullptr);

    /// May be called at any time; takes effect at once.
    void setOptions(const UpdateOptions &options);

    /// To be called before start().
    void setAbilities(const SystemAbilities &abilities);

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
    QVariantList updates() const;
    QString errorText() const;
    /// All about the error, or else about the last install that failed; may be empty.
    QString failureReport() const;
    /// In the state AppsNeedRestart: whether to log out, which covers all programs.
    bool logOutNeeded() const;
    QStringList programsToRestart() const;
    QDateTime lastChecked() const;
    QDateTime pausedUntil() const;

    /// Whether these updates should be installed during a restart.
    bool waitsForRestart() const;
    /// The package that made the Smart mode decide so; empty otherwise.
    QString restartReason() const;
    /// The user said "not this time": an ordinary restart will not install the updates.
    bool skipsNextRestart() const;
    /// False until a check has succeeded.
    bool updatesKnown() const;

    /// Whether updates can wait for a restart on this system.
    bool canInstallDuringRestart() const;

    // For the user, unless `unattended`: these may lead to a password prompt.
    Q_INVOKABLE void checkNow();
    Q_INVOKABLE void download();
    Q_INVOKABLE void installNow(bool unattended = false);
    Q_INVOKABLE void installAtNextRestart(bool thenPowerOff = false, bool unattended = false);
    Q_INVOKABLE void cancelInstallAtNextRestart();
    Q_INVOKABLE void pause(int days);
    Q_INVOKABLE void resume();
    Q_INVOKABLE void dismissAppsNeedRestart();

Q_SIGNALS:
    void stateChanged();
    void progressChanged();
    /// Something was installed into the running system.
    void installedLive();
    /// The offline install is scheduled as installAtNextRestart() asked.
    void readyToRestart(bool thenPowerOff);
    /// Good news worth a notification.
    void updatesInstalled(UpdateController::Outcome outcome);

private:
    enum class Operation { None, Status, Recheck, Check, Stage, Schedule, Unschedule, Install, Programs, Investigate };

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
    bool isSecurityDue() const;
    void startCheck(bool byUser, bool refresh, UpdateBackend::Scope scope);
    UpdateBackend::Scope lastScope() const;
    void startStage(bool byUser);
    void startSchedule(bool automatic);
    void startUnschedule(bool automatic);

    void judgeUpdates();

    void onOfflineStatus(const OfflineStatus &status);
    void onChecked(const QList<PendingUpdate> &updates, bool staged);
    void onInstalled();
    void onOutdatedPrograms(const QStringList &names);
    void onChangedElsewhere();
    void onInvestigated(const FailureFacts &facts);
    void onFailed(const QString &message);

    void explain(const QString &message, FailureContext::Task task, const QList<PendingUpdate> &attempted = {});
    void rememberStaged();
    void addLeftovers(const QList<PendingUpdate> &installed);

    QString problemText() const;
    QString fingerprint() const;
    static QString bootId();
    static QString sessionId();

    /// What still uses files from before an install into the running system.
    struct Leftovers {
        bool system = false;
        bool session = false;
        QStringList programs;
    };

    UpdateBackend *const m_backend;
    UpdateMemory *const m_memory;
    UpdateOptions m_options;
    SystemAbilities m_abilities;
    QTimer m_timer;
    QTimer m_lookAgain;
    Operation m_operation = Operation::None;
    State m_state = UpToDate;
    QList<PendingUpdate> m_updates;
    OfflineStatus m_offline;
    Leftovers m_leftovers;
    QString m_error;
    QString m_report; // about m_error, unless the memory has it
    FailureContext m_failure;
    QDateTime m_begun; // when the running operation did
    QString m_restartReason;
    int m_progress = 0;
    bool m_byUser = false;
    UpdateBackend::Scope m_checkScope = UpdateBackend::Scope::Everything;
    bool m_refreshed = false; // whether the running check looks beyond the metadata on disk
    bool m_replacing = false; // whether the running check may cancel what is scheduled
    bool m_powerOff = false;
    bool m_automatic = false; // whether scheduling is our idea rather than the user's
    bool m_scheduleRefused = false; // did not work without the user
    bool m_keepError = false;
    bool m_followsChange = false; // whether the running check is only about what another program did
    bool m_known = false;
    bool m_stagedByUser = false; // offline, although the options would not have chosen that
    bool m_verifyInstall = false; // an offline install should have run; find out if it did
};
