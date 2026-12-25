// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>

class QDBusMessage;

/// Ends the Plasma session in the way that installs the scheduled updates.
class SessionRestarter : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    /// Plasma's own restart screen, with its countdown and cancel button.
    Q_INVOKABLE void promptRestart();

    /// Plasma's screen for logging out.
    void promptLogOut();

    /// A restart without the question. Programs can still ask about unsaved work.
    void restart();

#ifdef UPDATER_SINGLE_RESTART
    /**
     * Experimental. Closes the session, then restarts only the services and
     * programs, not the kernel or firmware. systemd notices the scheduled
     * update on the way up and installs it, and the computer then restarts or
     * turns off once. The normal way needs two full restarts.
     */
    Q_INVOKABLE void restartOnce();
#endif

Q_SIGNALS:
    void failed(const QString &message);

private:
    void callPlasma(const QDBusMessage &message);
#ifdef UPDATER_SINGLE_RESTART
    void softReboot();
#endif
};
