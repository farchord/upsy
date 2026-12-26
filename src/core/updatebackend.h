// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

struct PendingUpdate {
    /// What the update's advisory asks for.
    enum class Restart {
        Unknown, // which does not mean "nothing": packagers forget this
        Application,
        Session,
        System,
    };

    QString name;
    QString version;
    QString arch;
    QString repository;
    QString action; // "Upgrade", "Install", "Remove" or "Other"
    Restart restart = Restart::Unknown;
    QString description = {}; // what the package is; plain text, may be empty
};

/// What the package manager has prepared for the next restart.
struct OfflineStatus {
    enum LastInstall { Unknown, Succeeded, Failed };

    bool staged = false; // downloaded, ready to be scheduled
    bool scheduled = false; // will be installed at the next restart
    LastInstall lastInstall = Unknown; // during an earlier restart, until forgetLastInstall()
    QString lastError;
    QString upgradeTo = {}; // version of the whole system that is downloaded; empty if none is
    bool upgradeScheduled = false; // the next restart upgrades the system
};

/// What the program was doing when something failed.
struct FailureContext {
    enum Task { Check, Download, Install, InstallDuringRestart, Schedule, DownloadUpgrade, UpgradeDuringRestart };

    Task task = Check;
    QDateTime since; // when it began; does not matter for what ran during a restart
    QList<PendingUpdate> attempted = {}; // what should have been installed; empty for the other tasks
    QString version = {}; // of the system, when upgrading it
};

/// What can be found out about a failure afterwards.
struct FailureFacts {
    QString packageManager;
    QString errorCode; // the package manager's own name for the problem
    bool installedKnown = false;
    QHash<QString, QStringList> installed; // versions by "name.arch", of the attempted packages
    QString command; // for a terminal, shows more; may be empty
    QString log;
    QString logCommand; // how to get at the log as an administrator
    QString otherErrors;
};

/**
 * One package manager. All calls return at once and answer with a signal.
 * Only one operation runs at a time; UpdateController takes care of that.
 *
 * `interactive` says whether the user is waiting, so that a password may be
 * asked for. Background work must pass false. stage() and installNow() are about
 * what the last check found, and nothing else.
 */
class UpdateBackend : public QObject
{
    Q_OBJECT
public:
    enum class AfterInstall { Restart, PowerOff };
    Q_ENUM(AfterInstall)
    /// Security: only packages that a security advisory asks to update.
    enum class Scope { Everything, Security };
    Q_ENUM(Scope)

    using QObject::QObject;

    /// Answers with offlineStatus().
    virtual void queryOfflineStatus() = 0;
    /// Clears OfflineStatus::lastInstall. Does not answer.
    virtual void forgetLastInstall() = 0;
    /// Finds updates. `refresh` ignores cached metadata, unless an install is
    /// scheduled: refreshing would cancel it, which only `mayCancel` allows.
    /// Answers with checked().
    virtual void check(bool refresh, Scope scope, bool mayCancel = false) = 0;
    /// Downloads and prepares an offline install without scheduling it. Answers with staged().
    virtual void stage(bool interactive) = 0;
    /// Schedules what stage() prepared. Answers with scheduled().
    virtual void schedule(AfterInstall after, bool interactive) = 0;
    /// Undoes schedule() but keeps the downloads. Answers with unscheduled().
    virtual void unschedule(bool interactive) = 0;
    /// Downloads and installs into the running system. Answers with installed().
    virtual void installNow(bool interactive) = 0;
    /// Downloads a new version of the whole system. The user has to be there for
    /// this. Answers with upgradePrepared(). Until cancelUpgrade() or the restart,
    /// nothing else may be done: the package manager only thinks of the new version.
    virtual void prepareUpgrade(const QString &version) = 0;
    /// Lets the next restart install what prepareUpgrade() downloaded. Answers with scheduled().
    virtual void scheduleUpgrade() = 0;
    /// Forgets the upgrade, scheduled or not. Answers with upgradeCancelled().
    virtual void cancelUpgrade(bool interactive) = 0;
    /// Answers with repositories(), or not at all. May run beside other operations.
    virtual void findRepositories() = 0;
    /// Finds running programs that still use files from before an update. Answers with outdatedPrograms().
    virtual void findOutdatedPrograms() = 0;
    /// Collects what there is to know about the last failure. Always answers with investigated().
    virtual void investigate(const FailureContext &context) = 0;

Q_SIGNALS:
    void offlineStatus(const OfflineStatus &status);
    /// `staged` says whether exactly these updates are ready for an offline install.
    void checked(const QList<PendingUpdate> &updates, bool staged);
    void staged();
    void scheduled();
    void unscheduled();
    void installStarted(); // downloads are done, packages are being changed
    void installed();
    /// `changes` is everything that the upgrade will do.
    void upgradePrepared(const QList<PendingUpdate> &changes);
    void upgradeCancelled();
    /// The names of all that are enabled.
    void repositories(const QStringList &names);
    void outdatedPrograms(const QStringList &names);
    void investigated(const FailureFacts &facts);
    void progress(int percent);
    void failed(const QString &message);
    /// Something else may have installed, prepared or scheduled updates. Can come at any time.
    void changedElsewhere();
};
