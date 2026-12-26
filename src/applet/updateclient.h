// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "stateicons.h"

#include <QDBusConnection>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

class QDBusServiceWatcher;

/**
 * The other end of UpdateService: mirrors the program in the background and
 * passes on what the user picks. Follows the demo while one is running.
 */
class UpdateClient : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    /// False until the program has answered.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString details READ details NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(bool scheduled READ scheduled NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(bool logOutNeeded READ logOutNeeded NOTIFY changed)
    Q_PROPERTY(bool canInstallDuringRestart READ canInstallDuringRestart NOTIFY changed)
    Q_PROPERTY(QString failureReport READ failureReport NOTIFY changed)
    Q_PROPERTY(QString newVersion READ newVersion NOTIFY changed)
    Q_PROPERTY(QString newVersionName READ newVersionName NOTIFY changed)
    Q_PROPERTY(QString newVersionDetails READ newVersionDetails NOTIFY changed)
    Q_PROPERTY(bool canUpgradeSystem READ canUpgradeSystem NOTIFY changed)
    Q_PROPERTY(bool readyToUpgradeSystem READ readyToUpgradeSystem NOTIFY changed)
    Q_PROPERTY(bool upgradeScheduled READ upgradeScheduled NOTIFY changed)
    Q_PROPERTY(QStringList repositories READ repositories NOTIFY changed)
    Q_PROPERTY(qlonglong restartAt READ restartAt NOTIFY changed)
    Q_PROPERTY(int snoozesLeft READ snoozesLeft NOTIFY changed)
    Q_PROPERTY(QVariantList updates READ updates NOTIFY updatesChanged)
    Q_PROPERTY(QStringList demoActions READ demoActions NOTIFY demoActionsChanged)
public:
    explicit UpdateClient(QObject *parent = nullptr);

    bool available() const;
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
    QVariantList updates() const;
    QStringList demoActions() const;

    /// The arguments are here so that QML asks again when they change.
    Q_INVOKABLE QIcon icon(const QString &state, const QColor &textColor);
    /// Starts the program if it is not running.
    Q_INVOKABLE void start();
    Q_INVOKABLE void check();
    Q_INVOKABLE void download();
    Q_INVOKABLE void installNow();
    Q_INVOKABLE void cancelInstallAtNextRestart();
    Q_INVOKABLE void updateAndRestart();
    Q_INVOKABLE void updateAndPowerOff();
    Q_INVOKABLE void downloadUpgrade();
    Q_INVOKABLE void upgradeAndRestart();
    Q_INVOKABLE void cancelUpgrade();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void logOut();
    Q_INVOKABLE void pause(int days);
    Q_INVOKABLE void resume();
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void snooze();
    Q_INVOKABLE void runDemo(int index);

Q_SIGNALS:
    void changed();
    void updatesChanged();
    void demoActionsChanged();
    /// The user clicked a notification.
    void showRequested();

private Q_SLOTS:
    void onPropertiesChanged(const QString &interface, const QVariantMap &changes, const QStringList &invalidated);

private:
    void chooseService();
    void follow(const QString &service);
    void apply(const QVariantMap &changes);
    void call(const QString &method, const QVariantList &arguments = {});

    QDBusConnection m_bus;
    QDBusServiceWatcher *const m_watcher;
    QString m_service;
    QVariantMap m_values;
    QVariantList m_updates;
    StateIcons m_icons;
};
