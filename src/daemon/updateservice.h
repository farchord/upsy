// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatecontroller.h"

#include <functional>

class ReleaseFinder;
class SessionRestarter;
class RestartPolicy;
class StatePresenter;

/**
 * What the tray widget, or any other front end, sees of the update program: an
 * object on the session bus. Properties announce their changes in the usual way,
 * with org.freedesktop.DBus.Properties.PropertiesChanged.
 */
class UpdateService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.upsy.Updates")
    /// The name of an UpdateController::State, such as "RestartToInstall".
    Q_PROPERTY(QString State READ state)
    /// The state in words, translated.
    Q_PROPERTY(QString Title READ title)
    Q_PROPERTY(QString Details READ details)
    Q_PROPERTY(bool Busy READ busy)
    Q_PROPERTY(bool Checking READ checking)
    Q_PROPERTY(bool Scheduled READ scheduled)
    Q_PROPERTY(int Progress READ progress)
    /// In the state AppsNeedRestart: whether LogOut() is what is left to do.
    Q_PROPERTY(bool LogOutNeeded READ logOutNeeded)
    /// Whether Download() makes sense: updates can wait for a restart on this system.
    Q_PROPERTY(bool CanInstallDuringRestart READ canInstallDuringRestart)
    /// All about the error, or else about the last install that failed, as plain text. May be empty.
    Q_PROPERTY(QString FailureReport READ failureReport)
    /// The next version of the system, such as "46", and its name with that. Empty if there is none.
    Q_PROPERTY(QString NewVersion READ newVersion)
    Q_PROPERTY(QString NewVersionName READ newVersionName)
    /// A web page about it. May be empty.
    Q_PROPERTY(QString NewVersionDetails READ newVersionDetails)
    /// Whether this system can upgrade itself at all, and whether DownloadUpgrade() works right now.
    Q_PROPERTY(bool CanUpgradeSystem READ canUpgradeSystem)
    Q_PROPERTY(bool ReadyToUpgradeSystem READ readyToUpgradeSystem)
    /// Whether the next restart upgrades the system.
    Q_PROPERTY(bool UpgradeScheduled READ upgradeScheduled)
    /// The names of all enabled repositories.
    Q_PROPERTY(QStringList Repositories READ repositories)
    /// When the computer restarts by itself, in milliseconds since 1970. 0 if no countdown runs.
    Q_PROPERTY(qlonglong RestartAt READ restartAt)
    /// How often Snooze() can still put that off.
    Q_PROPERTY(int SnoozesLeft READ snoozesLeft)
    /// Each has "name", "version", "arch", "repository", "action" and "description".
    Q_PROPERTY(QList<QVariantMap> Updates READ updates)
    /// What RunDemo() offers, translated. Empty unless this is a demo.
    Q_PROPERTY(QStringList DemoActions READ demoActions)
public:
    struct DemoAction {
        QString text;
        std::function<void()> run;
    };

    /// Ends the session. Must ask the user first, unless it is `unattended`.
    using RestartFunction = std::function<void(bool unattended)>;

    /// None of the arguments is owned.
    UpdateService(UpdateController *controller, RestartPolicy *policy, const StatePresenter *presenter, RestartFunction restart, QObject *parent = nullptr);

    /// Not owned. Without one, no new versions of the system are shown.
    void setReleaseFinder(ReleaseFinder *finder);
    /// What LogOut() does. Must ask the user first.
    void setLogOutFunction(const std::function<void()> &logOut);
    void setDemoActions(const QList<DemoAction> &actions);

    /// False if another program already uses the name.
    bool registerOnBus(const QString &name);

    static QString name();
    static QString demoName();
    /// Asks the front ends of a running program to open.
    static void requestShow(const QString &name);

    QString state() const;
    QString title() const;
    QString details() const;
    bool busy() const;
    bool checking() const;
    bool scheduled() const;
    int progress() const;
    bool logOutNeeded() const;
    bool canInstallDuringRestart() const;
    QString failureReport() const;
    QString newVersion() const;
    QString newVersionName() const;
    QString newVersionDetails() const;
    bool canUpgradeSystem() const;
    bool readyToUpgradeSystem() const;
    bool upgradeScheduled() const;
    QStringList repositories() const;
    qlonglong restartAt() const;
    int snoozesLeft() const;
    QList<QVariantMap> updates() const;
    QStringList demoActions() const;

    /// Finishes the job in the way that the options call for.
    void proceed(bool unattended);

public Q_SLOTS:
    void Check();
    void Download();
    void InstallNow();
    void InstallAtNextRestart();
    void CancelInstallAtNextRestart();
    void UpdateAndRestart();
    void UpdateAndPowerOff();
    /// Downloads NewVersion. Nothing is installed before UpgradeAndRestart().
    void DownloadUpgrade();
    void UpgradeAndRestart();
    void CancelUpgrade();
    void Restart();
    void LogOut();
    void Pause(int days);
    void Resume();
    void Dismiss();
    void Snooze();
    void Show();
    void RunDemo(int index);

Q_SIGNALS:
    /// The user asked to see the updates, for example by clicking a notification.
    void ShowRequested();

private:
    void announceChanges();
    void updateThenRestart(bool powerOff, bool unattended = false);

    UpdateController *const m_controller;
    RestartPolicy *const m_policy;
    const StatePresenter *const m_presenter;
    const RestartFunction m_restart;
    ReleaseFinder *m_finder = nullptr;
    std::function<void()> m_logOut;
    QList<DemoAction> m_demoActions;
    QVariantMap m_announced;
    bool m_restartAfterScheduling = false;
    bool m_unattended = false;
};
