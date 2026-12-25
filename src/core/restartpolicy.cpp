// SPDX-License-Identifier: GPL-2.0-or-later
#include "restartpolicy.h"

#include <utility>

RestartPolicy::RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, QObject *parent)
    : RestartPolicy(controller, memory, guard, Timing(), parent)
{
}

RestartPolicy::RestartPolicy(UpdateController *controller, UpdateMemory *memory, RestartGuard *guard, const Timing &timing, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
    , m_memory(memory)
    , m_guard(guard)
    , m_timing(timing)
    , m_notBefore(QDateTime::currentDateTime().addMSecs(timing.grace))
{
    // Short ticks instead of long timers, so that sleep and clock changes do no harm.
    m_tick.setInterval(timing.tick);
    connect(&m_tick, &QTimer::timeout, this, &RestartPolicy::evaluate);
    m_tick.start();
    m_countdown.setSingleShot(true);
    connect(&m_countdown, &QTimer::timeout, this, &RestartPolicy::onCountdownEnd);

    connect(controller, &UpdateController::stateChanged, this, &RestartPolicy::evaluate);
    // Restarting after an install is a new request, so its time starts anew.
    connect(controller, &UpdateController::installedLive, this, &RestartPolicy::startOver);
    connect(guard, &RestartGuard::awayChanged, this, &RestartPolicy::evaluate);
    connect(guard, &RestartGuard::answered, this, &RestartPolicy::onAnswered);
}

void RestartPolicy::setOptions(const UpdateOptions &options)
{
    const bool differs = options.insistence != m_options.insistence;
    m_options = options;
    if (differs) {
        stopCountdown();
    }
    evaluate();
    Q_EMIT changed();
}

UpdateOptions::Insistence RestartPolicy::insistence() const
{
    return m_options.insistence;
}

QDateTime RestartPolicy::countdownEnd() const
{
    return m_countdownEnd;
}

QDateTime RestartPolicy::deadline() const
{
    const QDateTime since = m_memory->waitingSince();
    if (m_options.insistence != UpdateOptions::Deadline || !since.isValid()) {
        return {};
    }
    return std::max(since.addMSecs(m_options.deadlineDays * 24 * m_timing.hour), m_memory->snoozedUntil());
}

int RestartPolicy::snoozesLeft() const
{
    return std::max(0, m_options.snoozes - m_memory->snoozesUsed());
}

void RestartPolicy::snooze()
{
    if (!m_countdownEnd.isValid() || m_options.insistence != UpdateOptions::Deadline || snoozesLeft() == 0) {
        return;
    }
    m_memory->setSnoozesUsed(m_memory->snoozesUsed() + 1);
    m_memory->setSnoozedUntil(QDateTime::currentDateTime().addMSecs(m_timing.snooze));
    stopCountdown();
    Q_EMIT changed();
}

void RestartPolicy::startOver()
{
    m_memory->setWaitingSince({});
    m_memory->setLastReminder({});
    m_memory->setSnoozedUntil({});
    m_memory->setSnoozesUsed(0);
    stopCountdown();
}

/// Whether something is waiting for the user.
bool RestartPolicy::waiting() const
{
    switch (m_controller->state()) {
    case UpdateController::UpdatesAvailable:
    case UpdateController::RestartToInstall:
    case UpdateController::RestartToFinish:
        return true;
    default:
        return false;
    }
}

bool RestartPolicy::mayAct() const
{
    if (m_options.insistence != UpdateOptions::WhenAway && m_options.insistence != UpdateOptions::Deadline) {
        return false;
    }
    if (!waiting() || m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        return false;
    }
    // Someone who downloads by hand may have a reason, such as a metered connection.
    return m_controller->state() != UpdateController::UpdatesAvailable || (m_options.autoDownload && !m_controller->waitsForRestart());
}

bool RestartPolicy::activeHours() const
{
    const int from = m_options.activeFromHour;
    const int to = m_options.activeToHour;
    const int now = QTime::currentTime().hour();
    return from <= to ? now >= from && now < to : now >= from || now < to;
}

bool RestartPolicy::wantsToAct() const
{
    const QDateTime now = QDateTime::currentDateTime();
    if (!mayAct() || m_controller->busy() || now < m_notBefore) {
        return false;
    }
    if (m_options.insistence == UpdateOptions::WhenAway) {
        return m_guard->away() && !activeHours();
    }
    return deadline().isValid() && now >= deadline();
}

/// Daily at first, then more and more often.
qint64 RestartPolicy::reminderGap(qint64 waited) const
{
    const qint64 day = 24 * m_timing.hour;
    if (waited < 3 * day) {
        return day;
    }
    return waited < 7 * day ? 12 * m_timing.hour : 6 * m_timing.hour;
}

void RestartPolicy::evaluate()
{
    if (m_controller->busy()) {
        // Looking for something may go on during a countdown. Anything else changes the updates.
        if (!m_controller->reading()) {
            stopCountdown();
        }
        return;
    }
    if (!waiting()) {
        stopCountdown();
        const auto state = m_controller->state();
        const bool done = state == UpdateController::UpToDate || state == UpdateController::AppsNeedRestart;
        if (done && m_controller->updatesKnown() && m_memory->waitingSince().isValid()) {
            startOver();
        }
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime since = m_memory->waitingSince();
    if (!since.isValid() || since > now) {
        m_memory->setWaitingSince(now);
        m_memory->setLastReminder(now);
        Q_EMIT changed();
    }

    if (m_countdownEnd.isValid()) {
        if (!wantsToAct()) {
            stopCountdown(); // for example because the user is back
        }
        return;
    }
    if (wantsToAct()) {
        if (!m_asking) {
            m_asking = true;
            m_guard->ask();
        }
        return;
    }
    if (m_options.insistence != UpdateOptions::Quiet && !m_guard->away() && m_memory->pausedUntil() <= now) {
        const QDateTime last = m_memory->lastReminder();
        if (!last.isValid() || last > now || last.msecsTo(now) >= reminderGap(m_memory->waitingSince().msecsTo(now))) {
            m_memory->setLastReminder(now);
            Q_EMIT remind();
        }
    }
}

void RestartPolicy::onAnswered(const QString &reason)
{
    if (!std::exchange(m_asking, false)) {
        return;
    }
    const bool final = std::exchange(m_finalAsk, false);
    if (!reason.isEmpty() || !wantsToAct()) {
        if (!reason.isEmpty()) {
            qInfo("Not restarting now: %s", qUtf8Printable(reason));
        }
        stopCountdown();
        return; // the next tick tries again
    }
    if (final) {
        // If the restart is cancelled, leave the user alone for a while.
        m_notBefore = QDateTime::currentDateTime().addMSecs(m_timing.hour);
        stopCountdown();
        Q_EMIT act();
        return;
    }
    const int length = m_options.insistence == UpdateOptions::WhenAway ? m_timing.awayCountdown : m_timing.deadlineCountdown;
    m_countdownEnd = QDateTime::currentDateTime().addMSecs(length);
    m_countdown.start(length);
    Q_EMIT countdownStarted();
    Q_EMIT changed();
}

void RestartPolicy::onCountdownEnd()
{
    // Things may have changed since the countdown began.
    m_asking = true;
    m_finalAsk = true;
    m_guard->ask();
}

void RestartPolicy::stopCountdown()
{
    m_countdown.stop();
    if (m_finalAsk) {
        m_finalAsk = false;
        m_asking = false;
    }
    if (m_countdownEnd.isValid()) {
        m_countdownEnd = {};
        Q_EMIT countdownStopped();
        Q_EMIT changed();
    }
}
