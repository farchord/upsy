// SPDX-License-Identifier: GPL-2.0-or-later
#include "fakebackend.h"

#include <algorithm>
#include <memory>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
QString identity(const PendingUpdate &update)
{
    return update.name + u' ' + update.version;
}
}

FakeBackend::FakeBackend(int stepMilliseconds, QObject *parent)
    : UpdateBackend(parent)
    , m_step(stepMilliseconds)
{
}

template<typename Function>
void FakeBackend::later(const QString &call, int steps, Function done)
{
    calls.append(call);
    auto timer = new QTimer(this);
    auto step = std::make_shared<int>(0);
    connect(timer, &QTimer::timeout, this, [this, timer, step, steps, done] {
        if (++*step < steps) {
            Q_EMIT progress(100 * *step / steps);
            return;
        }
        timer->stop();
        timer->deleteLater();
        if (!failNext.isEmpty()) {
            Q_EMIT failed(std::exchange(failNext, {}));
            return;
        }
        done();
    });
    timer->start(m_step);
}

void FakeBackend::queryOfflineStatus()
{
    later(u"status"_s, 1, [this] {
        const OfflineStatus answer = offline; // which may change while it is handled
        Q_EMIT offlineStatus(answer);
    });
}

void FakeBackend::forgetLastInstall()
{
    offline.lastInstall = OfflineStatus::Unknown;
}

void FakeBackend::check(bool refresh, Scope scope, bool mayCancel)
{
    const bool security = scope == Scope::Security;
    later((refresh ? u"check"_s : u"check cached"_s) + (security ? u" security"_s : QString()), 1, [this, security, refresh, mayCancel] {
        if (refresh && mayCancel) {
            offline.scheduled = false;
        }
        m_found = security ? availableSecurity : available;
        Q_EMIT checked(m_found, offline.staged && std::ranges::equal(m_found, m_staged, {}, identity, identity));
    });
}

void FakeBackend::stage(bool interactive)
{
    later(interactive ? u"stage interactive"_s : u"stage"_s, 10, [this] {
        m_staged = m_found;
        offline.staged = true;
        Q_EMIT staged();
    });
}

void FakeBackend::schedule(AfterInstall after, bool interactive)
{
    later((after == AfterInstall::PowerOff ? u"schedule poweroff"_s : u"schedule"_s) + (interactive ? QString() : u" unattended"_s), 1, [this] {
        offline.scheduled = true;
        Q_EMIT scheduled();
    });
}

void FakeBackend::unschedule(bool)
{
    later(u"unschedule"_s, 1, [this] {
        offline.scheduled = false;
        Q_EMIT unscheduled();
    });
}

void FakeBackend::installNow(bool interactive)
{
    later(interactive ? u"install"_s : u"install unattended"_s, 5, [this] {
        Q_EMIT installStarted();
        later(u"transaction"_s, 5, [this] {
            available.clear();
            availableSecurity.clear();
            offline = {};
            Q_EMIT installed();
        });
    });
}

void FakeBackend::prepareUpgrade(const QString &version)
{
    later(u"upgrade "_s + version, 10, [this, version] {
        offline = {};
        offline.upgradeTo = version;
        Q_EMIT upgradePrepared(upgrade);
    });
}

void FakeBackend::scheduleUpgrade()
{
    later(u"schedule upgrade"_s, 1, [this] {
        offline.upgradeScheduled = true;
        Q_EMIT scheduled();
    });
}

void FakeBackend::cancelUpgrade(bool interactive)
{
    later(interactive ? u"cancel upgrade"_s : u"cancel upgrade unattended"_s, 1, [this] {
        offline = {};
        Q_EMIT upgradeCancelled();
    });
}

void FakeBackend::findRepositories()
{
    Q_EMIT repositories(enabledRepositories);
}

void FakeBackend::findOutdatedPrograms()
{
    later(u"programs"_s, 1, [this] {
        Q_EMIT outdatedPrograms(outdated);
    });
}

void FakeBackend::investigate(const FailureContext &context)
{
    investigatedContext = context;
    later(u"investigate"_s, 1, [this] {
        Q_EMIT investigated(facts);
    });
}
