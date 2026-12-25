// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "restartguard.h"
#include "updatecontroller.h"

#include <QDateTime>
#include <QTimer>

/**
 * Decides when to remind the user of waiting updates, and when to install them
 * and restart without being told to. The latter only happens if the user chose
 * WhenAway or Deadline, never while updates are paused or an operation runs, and
 * always after a countdown.
 */
class RestartPolicy : public QObject
{
    Q_OBJECT
public:
    /// In milliseconds. The demo and the tests use shorter ones.
    struct Timing {
        qint64 hour = 60 * 60 * 1000; ///< of reminders and deadlines
        int awayCountdown = 2 * 60 * 1000;
        int deadlineCountdown = 15 * 60 * 1000;
        qint64 snooze = 4 * 60 * 60 * 1000;
        /// No countdown this soon after the program started.
        qint64 grace = 15 * 60 * 1000;
        int tick = 60 * 1000;
    };

    /// None of the arguments is owned.
    RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, const Timing &timing, QObject *parent = nullptr);
    RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, QObject *parent = nullptr);

    void setOptions(const UpdateOptions &options);

    UpdateOptions::Insistence insistence() const;
    /// When the running countdown ends; invalid if there is none.
    QDateTime countdownEnd() const;
    /// When the updates will no longer wait; invalid without a deadline.
    QDateTime deadline() const;
    /// Whether the user's choice allows finishing the current updates without asking.
    bool mayAct() const;
    int snoozesLeft() const;

    /// Puts off a Deadline countdown, as long as snoozes are left.
    void snooze();
    /// Forgets how long the updates have been waiting.
    void startOver();

Q_SIGNALS:
    void changed();
    /// Time to tell the user again.
    void remind();
    void countdownStarted();
    void countdownStopped();
    /// Install the updates now, and restart if they need it. Nobody may be
    /// there, so do not ask for a password.
    void act();

private:
    void evaluate();
    bool waiting() const;
    bool wantsToAct() const;
    bool activeHours() const;
    qint64 reminderGap(qint64 waited) const;
    void onAnswered(const QString &reason);
    void onCountdownEnd();
    void stopCountdown();

    UpdateController *const m_controller;
    UpdateMemory *const m_memory;
    RestartGuard *const m_guard;
    const Timing m_timing;
    UpdateOptions m_options;
    QTimer m_tick;
    QTimer m_countdown;
    QDateTime m_countdownEnd;
    QDateTime m_notBefore;
    bool m_asking = false;
    bool m_finalAsk = false;
};
