// SPDX-License-Identifier: GPL-2.0-or-later
#include "sessionrestarter.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <limits>

using namespace Qt::StringLiterals;

#ifdef UPDATER_SINGLE_RESTART
namespace
{
// From org.freedesktop.login1(5)
constexpr qulonglong SoftReboot = 1ULL << 2;
}
#endif

void SessionRestarter::promptRestart()
{
    callPlasma(QDBusMessage::createMethodCall(u"org.kde.LogoutPrompt"_s, u"/LogoutPrompt"_s, u"org.kde.LogoutPrompt"_s, u"promptReboot"_s));
}

void SessionRestarter::promptLogOut()
{
    callPlasma(QDBusMessage::createMethodCall(u"org.kde.LogoutPrompt"_s, u"/LogoutPrompt"_s, u"org.kde.LogoutPrompt"_s, u"promptLogout"_s));
}

void SessionRestarter::restart()
{
    callPlasma(QDBusMessage::createMethodCall(u"org.kde.Shutdown"_s, u"/Shutdown"_s, u"org.kde.Shutdown"_s, u"logoutAndReboot"_s));
}

void SessionRestarter::callPlasma(const QDBusMessage &message)
{
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (watcher->isError() && watcher->error().type() != QDBusError::NoReply) {
            Q_EMIT failed(watcher->error().message());
        }
    });
}

#ifdef UPDATER_SINGLE_RESTART
void SessionRestarter::restartOnce()
{
    // Lets programs ask about unsaved work. Answers false if the user cancels.
    const auto message = QDBusMessage::createMethodCall(u"org.kde.ksmserver"_s, u"/KSMServer"_s, u"org.kde.KSMServerInterface"_s, u"closeSession"_s);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, std::numeric_limits<int>::max()), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QDBusPendingReply<bool> reply = *watcher;
        if (reply.isError()) {
            Q_EMIT failed(reply.error().message());
        } else if (reply.value()) {
            softReboot();
        }
    });
}

void SessionRestarter::softReboot()
{
    auto message = QDBusMessage::createMethodCall(u"org.freedesktop.login1"_s,
                                                  u"/org/freedesktop/login1"_s,
                                                  u"org.freedesktop.login1.Manager"_s,
                                                  u"RebootWithFlags"_s);
    message.setArguments({SoftReboot});
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (watcher->isError()) {
            Q_EMIT failed(watcher->error().message());
        }
    });
}
#endif
