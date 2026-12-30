// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatecontroller.h"

#include <KNotification>

#include <QPointer>
#include <QTimer>

class ReleaseFinder;
class RestartPolicy;
class StatePresenter;

/// Tells the user about states that need them, about finished updates, and
/// about a restart that is about to happen by itself.
class Notifier : public QObject
{
    Q_OBJECT
public:
    Notifier(const UpdateController *controller, RestartPolicy *policy, const StatePresenter *presenter, QObject *parent = nullptr);

    /// Tells about each new version of the system once.
    void announceRelease(const ReleaseFinder &finder, UpdateMemory *memory);
    /// What the demo does instead of a restart.
    void pretendRestart();

Q_SIGNALS:
    /// The user clicked a notification.
    void showRequested();
    /// The user does not want to wait for the countdown.
    void proceedRequested();

private:
    void announceError();
    void announceUpdates();
    void showCountdown();
    QString countdownTitle() const;
    KNotification *notify(const QString &event, const QString &title, const QString &text, KNotification::NotificationFlags flags = KNotification::CloseOnTimeout);

    const UpdateController *const m_controller;
    RestartPolicy *const m_policy;
    const StatePresenter *const m_presenter;
    UpdateController::State m_shown = UpdateController::UpToDate;
    QPointer<KNotification> m_countdown;
    QTimer m_countdownTick;
};
