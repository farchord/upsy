// SPDX-License-Identifier: GPL-2.0-or-later
#include "systemguard.h"

#include <KIdleTime>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QFile>

#include <fcntl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
const QString s_login = u"org.freedesktop.login1"_s;

/// The reasons are for the log, so they are not translated.
using Judge = QString (*)(const QDBusMessage &reply);

/// Programs that keep the session or the screen awake, such as video players.
QString judgeInhibition(const QDBusMessage &reply)
{
    return reply.arguments().value(0).toBool() ? u"a program keeps the computer awake"_s : QString();
}

QString judgeInhibitors(const QDBusMessage &reply)
{
    QString reason;
    const auto list = reply.arguments().value(0).value<QDBusArgument>();
    list.beginArray();
    while (!list.atEnd()) {
        QString what;
        QString who;
        QString why;
        QString mode;
        uint uid;
        uint pid;
        list.beginStructure();
        list >> what >> who >> why >> mode >> uid >> pid;
        list.endStructure();
        if (mode.startsWith("block"_L1) && what.split(u':').contains("shutdown"_L1)) {
            reason = who + u" blocks shutdowns: "_s + why;
        }
    }
    list.endArray();
    return reason;
}

QString judgeSessions(const QDBusMessage &reply)
{
    constexpr uint firstPerson = 1000; // below are the login screen and services
    QString reason;
    const auto list = reply.arguments().value(0).value<QDBusArgument>();
    list.beginArray();
    while (!list.atEnd()) {
        QString id;
        uint uid;
        QString user;
        QString seat;
        QDBusObjectPath path;
        list.beginStructure();
        list >> id >> uid >> user >> seat >> path;
        list.endStructure();
        if (uid >= firstPerson && uid < 60000 && uid != getuid()) {
            reason = u"somebody else is logged in"_s;
        }
    }
    list.endArray();
    return reason;
}

QString judgeBattery(const QDBusMessage &reply)
{
    return reply.arguments().value(0).value<QDBusVariant>().variant().toBool() ? u"the computer runs on battery"_s : QString();
}
}

SystemGuard::SystemGuard(bool demo, QObject *parent)
    : RestartGuard(parent)
    , m_demo(demo)
{
    auto idle = KIdleTime::instance();
    connect(idle, &KIdleTime::timeoutReached, this, [this, idle](int identifier) {
        if (identifier == m_timeout && !m_away) {
            m_away = true;
            idle->catchNextResumeEvent();
            Q_EMIT awayChanged();
        }
    });
    connect(idle, &KIdleTime::resumingFromIdle, this, [this] {
        if (m_away) {
            m_away = false;
            Q_EMIT awayChanged();
        }
    });
}

void SystemGuard::setAwayAfter(int milliseconds)
{
    if (milliseconds == m_awayAfter) {
        return;
    }
    m_awayAfter = milliseconds;
    if (m_timeout != 0) {
        KIdleTime::instance()->removeIdleTimeout(m_timeout);
    }
    m_timeout = KIdleTime::instance()->addIdleTimeout(std::chrono::milliseconds(milliseconds));
}

bool SystemGuard::packagesAreChanging()
{
    // RPM holds a lock meanwhile.
    for (const char *path : {"/usr/lib/sysimage/rpm/.rpm.lock", "/var/lib/rpm/.rpm.lock"}) {
        const int file = open(path, O_RDONLY | O_CLOEXEC);
        if (file < 0) {
            continue;
        }
        struct flock lock = {};
        lock.l_type = F_RDLCK; // only conflicts with somebody who writes
        lock.l_whence = SEEK_SET;
        const bool taken = fcntl(file, F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK;
        close(file);
        if (taken) {
            return true;
        }
    }
    return false;
}

bool SystemGuard::away() const
{
    return m_away;
}

void SystemGuard::ask()
{
    if (m_pending > 0) {
        return;
    }
    m_reason.clear();
    m_pending = 1; // released at the end
    if (!m_demo) {
        if (packagesAreChanging()) {
            m_reason = u"packages are being installed"_s;
        }
        // An optional service that is not there cannot object. Any other failure counts as a no.
        auto query = [this](const QDBusConnection &bus, const QDBusMessage &message, bool optional, Judge judge) {
            ++m_pending;
            auto watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, optional, judge] {
                watcher->deleteLater();
                if (!watcher->isError()) {
                    done(judge(watcher->reply()));
                } else if (optional && watcher->error().type() == QDBusError::ServiceUnknown) {
                    done({});
                } else {
                    done(watcher->error().message());
                }
            });
        };
        const auto session = QDBusConnection::sessionBus();
        const auto system = QDBusConnection::systemBus();
        auto inhibition = QDBusMessage::createMethodCall(u"org.kde.Solid.PowerManagement.PolicyAgent"_s,
                                                         u"/org/kde/Solid/PowerManagement/PolicyAgent"_s,
                                                         u"org.kde.Solid.PowerManagement.PolicyAgent"_s,
                                                         u"HasInhibition"_s);
        constexpr uint interruptSession = 1;
        constexpr uint changeScreenSettings = 4;
        inhibition.setArguments({interruptSession | changeScreenSettings});
        query(session, inhibition, true, judgeInhibition);

        auto login = [](const QString &method) {
            return QDBusMessage::createMethodCall(s_login, u"/org/freedesktop/login1"_s, u"org.freedesktop.login1.Manager"_s, method);
        };
        query(system, login(u"ListInhibitors"_s), false, judgeInhibitors);
        query(system, login(u"ListSessions"_s), false, judgeSessions);

        auto battery = QDBusMessage::createMethodCall(u"org.freedesktop.UPower"_s,
                                                      u"/org/freedesktop/UPower"_s,
                                                      u"org.freedesktop.DBus.Properties"_s,
                                                      u"Get"_s);
        battery.setArguments({u"org.freedesktop.UPower"_s, u"OnBattery"_s});
        query(system, battery, true, judgeBattery);
    }
    // Answers later in any case, never from within this call.
    QMetaObject::invokeMethod(
        this,
        [this] {
            done({});
        },
        Qt::QueuedConnection);
}

void SystemGuard::done(const QString &reason)
{
    if (!reason.isEmpty()) {
        m_reason = reason;
    }
    if (--m_pending == 0) {
        Q_EMIT answered(m_reason);
    }
}
