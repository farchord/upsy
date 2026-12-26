// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatebackend.h"

#include <QTimer>

/// Pretends to update. Used by `upsy --demo` and the tests; never touches the system.
class FakeBackend : public UpdateBackend
{
    Q_OBJECT
public:
    explicit FakeBackend(int stepMilliseconds, QObject *parent = nullptr);

    QList<PendingUpdate> available;
    QList<PendingUpdate> availableSecurity; // part of `available`
    OfflineStatus offline;
    QStringList outdated; // programs that need restarting after an install
    QList<PendingUpdate> upgrade; // what a new version of the system changes
    QStringList enabledRepositories;
    QString failNext; // when set, the next operation fails with this message
    FailureFacts facts; // what investigate() finds
    FailureContext investigatedContext;
    QStringList calls; // every operation, in order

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

private:
    template<typename Function>
    void later(const QString &call, int steps, Function done);

    const int m_step;
    QList<PendingUpdate> m_found;
    QList<PendingUpdate> m_staged;
};
