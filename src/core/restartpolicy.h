// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "restartguard.h"
#include "updatecontroller.h"

#include <QDateTime>
#include <QTimer>

/**
 * Decides when to tell the user about waiting updates and, in the Forceful mode,
 * when to restart without being told to. That never happens while updates are
 * paused or an operation runs, and always after a countdown.
 */
class RestartPolicy : public QObject
{
    Q_OBJECT
public:
    /// In milliseconds. The demo and the tests use shorter ones.
    struct Timing {
        qint64 minute = 60 * 1000; ///< of the options
        int countdown = 5 * 60 * 1000;
        qint64 snooze = 60 * 60 * 1000;
        /// No countdown this soon after the program started.
        qint64 grace = 15 * 60 * 1000;
        int tick = 60 * 1000;
    };
    static constexpr int Snoozes = 3;

    /// None of the arguments is owned.
    RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, const Timing &timing, QObject *parent = nullptr);
    RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, QObject *parent = nullptr);

    void setOptions(const UpdateOptions &options);
    const UpdateOptions &options() const;

    /// When the running countdown ends; invalid if there is none.
    QDateTime countdownEnd() const;
    /// When the updates will have been ready for long enough; invalid if that does not matter.
    QDateTime deadline() const;
    /// Whether the computer will restart by itself for the current updates.
    bool mayAct() const;
    int snoozesLeft() const;

    /// Puts off a countdown, as long as snoozes are left.
    void snooze();
    /// Forgets how long the updates have been waiting.
    void startOver();

Q_SIGNALS:
    void changed();
    /// Time to tell the user about the updates, or about the new version of the
    /// system. Once for each state after each check, also across logins.
    void announce();
    void countdownStarted();
    void countdownStopped();
    /// Restart now, which installs the updates. Nobody may be there, so do not
    /// ask for a password.
    void act();

private:
    void evaluate();
    void announceOnce();
    bool waiting() const;
    bool wantsToAct() const;
    void onLockedChanged();
    void onAnswered(const QString &reason);
    void onCountdownEnd();
    void stopCountdown();

    UpdateController *const m_controller;
    UpdateMemory *const m_memory;
    RestartGuard *const m_guard;
    const Timing m_timing;
    UpdateOptions m_options;
    bool m_optionsKnown = false;
    QTimer m_tick;
    QTimer m_countdown;
    QDateTime m_countdownEnd;
    QDateTime m_notBefore;
    bool m_asking = false;
    bool m_finalAsk = false;
};
