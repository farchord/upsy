// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "systemabilities.h"
#include "updatebackend.h"

#include <PackageKit/Transaction>

#include <QElapsedTimer>
#include <QHash>
#include <QTimer>
#include <QVariantMap>

#include <functional>

class QDBusMessage;

/**
 * Talks to PackageKit on the system bus. Its offline updates are shared by all
 * programs: Discover can replace, schedule or cancel what this class prepared,
 * and the other way around.
 */
class PackageKitBackend : public UpdateBackend
{
    Q_OBJECT
public:
    explicit PackageKitBackend(QObject *parent = nullptr);

    /// Leaves out what does not work here.
    void setAbilities(const SystemAbilities &abilities);

    void queryOfflineStatus() override;
    void forgetLastInstall() override;
    void check(bool refresh, Scope scope, bool mayCancel = false) override;
    void stage(bool interactive) override;
    void schedule(AfterInstall after, bool interactive) override;
    void unschedule(bool interactive) override;
    void installNow(bool interactive) override;
    void prepareUpgrade(const QString &version) override;
    void scheduleUpgrade() override;
    void cancelUpgrade(bool interactive) override;
    void findRepositories() override;
    void findOutdatedPrograms() override;
    void investigate(const FailureContext &context) override;

private Q_SLOTS:
    void onDaemonChanged();

private:
    using Transaction = PackageKit::Transaction;
    struct Offline {
        bool prepared = false;
        bool triggered = false;
        QString upgradeTo = {}; // the version of a prepared system upgrade, maybe another program's
        bool upgradeTriggered = false;
    };

    /// Calls `done` if the transaction succeeds, and fails the operation otherwise.
    void run(Transaction *transaction, bool interactive, std::function<void()> done);
    /// Calls `done` with what went wrong, or with nothing if the transaction succeeds.
    void tryRun(Transaction *transaction, bool interactive, std::function<void(const QString &error)> done);
    void callOffline(const QString &method, const QVariantList &arguments, bool interactive, std::function<void(const QDBusMessage &)> done);
    void readOffline(std::function<void(const Offline &)> done);
    void readPrepared(std::function<void(const QStringList &)> done);
    void readUpgradeTraces(std::function<void(bool)> done);
    void failWaitingUpgrade();
    void findUpdates(Scope scope, std::function<void(const QStringList &)> done);
    void describe(std::function<void(const QList<PendingUpdate> &)> done);
    void addDescriptions(const QStringList &ids, const QList<PendingUpdate> &updates, std::function<void(const QList<PendingUpdate> &)> done);
    void confirmWanted(std::function<void()> done);
    void download(bool interactive, std::function<void()> done);
    void downloadUpgrade(const QString &version);
    void fail(const QString &message);
    void readInstalled(const QStringList &names, std::function<void(bool known, const QHash<QString, QStringList> &versions)> done);
    void readLogs(const FailureContext &context, std::function<void(const QString &log, const QString &command, const QString &otherErrors)> done);

    QStringList m_wanted; // package IDs that the last check found, without what they pull in
    SystemAbilities m_abilities;
    QString m_errorCode; // of the last failure, if PackageKit gave one
    QTimer m_lookAgain;
    QElapsedTimer m_lastOwnWork;
};
