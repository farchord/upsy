// SPDX-License-Identifier: GPL-2.0-or-later
#include "restartpolicy.h"

#include <QMetaEnum>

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
    connect(guard, &RestartGuard::lockedChanged, this, &RestartPolicy::onLockedChanged);
    connect(guard, &RestartGuard::answered, this, &RestartPolicy::onAnswered);
}

void RestartPolicy::setOptions(const UpdateOptions &options)
{
    const bool differs = options.enabled != m_options.enabled || options.mode != m_options.mode || options.condition != m_options.condition;
    m_options = options;
    if (std::exchange(m_optionsKnown, true) && differs) {
        startOver(); // no restart right after the user changed this
    }
    evaluate();
    Q_EMIT changed();
}

const UpdateOptions &RestartPolicy::options() const
{
    return m_options;
}

QDateTime RestartPolicy::countdownEnd() const
{
    return m_countdownEnd;
}

QDateTime RestartPolicy::deadline() const
{
    const QDateTime since = m_memory->readySince();
    if (!mayAct() || m_options.condition != UpdateOptions::WhenReady || !since.isValid()) {
        return {};
    }
    return std::max(since.addMSecs(m_options.readyMinutes * m_timing.minute), m_memory->snoozedUntil());
}

int RestartPolicy::snoozesLeft() const
{
    return std::max(0, Snoozes - m_memory->snoozesUsed());
}

void RestartPolicy::snooze()
{
    if (!m_countdownEnd.isValid() || snoozesLeft() == 0) {
        return;
    }
    m_memory->setSnoozesUsed(m_memory->snoozesUsed() + 1);
    m_memory->setSnoozedUntil(QDateTime::currentDateTime().addMSecs(m_timing.snooze));
    stopCountdown();
    Q_EMIT changed();
}

void RestartPolicy::startOver()
{
    m_memory->setReadySince({});
    m_memory->setSnoozedUntil({});
    m_memory->setSnoozesUsed(0);
    stopCountdown();
}

/// Whether something is waiting for the user.
bool RestartPolicy::waiting() const
{
    return m_options.enabled && (m_controller->state() == UpdateController::UpdatesAvailable || m_controller->state() == UpdateController::RestartToInstall);
}

bool RestartPolicy::mayAct() const
{
    return m_options.enabled && m_options.mode == UpdateOptions::Forceful && m_controller->state() == UpdateController::RestartToInstall
        && !m_controller->skipsNextRestart() && m_memory->pausedUntil() <= QDateTime::currentDateTime();
}

bool RestartPolicy::wantsToAct() const
{
    const QDateTime now = QDateTime::currentDateTime();
    if (!mayAct() || m_controller->busy() || now < m_notBefore) {
        return false;
    }
    if (m_options.condition == UpdateOptions::WhenLocked) {
        const QDateTime since = m_guard->lockedSince();
        return since.isValid() && since.addMSecs(m_options.lockedMinutes * m_timing.minute) <= now && m_memory->snoozedUntil() <= now;
    }
    return deadline().isValid() && now >= deadline();
}

/// Whoever comes back should not find the rest of a countdown.
void RestartPolicy::onLockedChanged()
{
    if (!m_guard->lockedSince().isValid()) {
        stopCountdown();
    }
    evaluate(); // which may begin a new one
}

/// The interval of the checks is how often the user wants to hear about updates.
void RestartPolicy::announceOnce()
{
    const auto state = m_controller->state();
    if (!m_options.enabled || m_controller->busy() || m_countdownEnd.isValid() || (!waiting() && state != UpdateController::RestartToUpgrade)) {
        return;
    }
    if (m_guard->lockedSince().isValid() || m_memory->pausedUntil() > QDateTime::currentDateTime()) {
        return; // later
    }
    const QString name = QString::fromLatin1(QMetaEnum::fromType<UpdateController::State>().valueToKey(state));
    if (m_memory->rememberAnnounced(name)) {
        Q_EMIT announce();
    }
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
        if (m_controller->state() == UpdateController::UpToDate && m_controller->updatesKnown() && m_memory->readySince().isValid()) {
            startOver();
        }
        announceOnce();
        return;
    }

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime since = m_memory->readySince();
    if (m_controller->state() == UpdateController::RestartToInstall && (!since.isValid() || since > now)) {
        m_memory->setReadySince(now);
        Q_EMIT changed();
    }

    if (m_countdownEnd.isValid()) {
        if (!wantsToAct()) {
            stopCountdown();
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
    announceOnce();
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
        m_notBefore = QDateTime::currentDateTime().addMSecs(m_timing.snooze);
        stopCountdown();
        Q_EMIT act();
        return;
    }
    m_countdownEnd = QDateTime::currentDateTime().addMSecs(m_timing.countdown);
    m_countdown.start(m_timing.countdown);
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
