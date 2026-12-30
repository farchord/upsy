// SPDX-License-Identifier: GPL-2.0-or-later
#include "fakebackend.h"
#include "updatecontroller.h"

#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;

class ControllerTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<UpdateMemory> memory;
    UpdateOptions options;
    std::unique_ptr<FakeBackend> backend;
    std::unique_ptr<UpdateController> controller;

    const QList<PendingUpdate> someUpdates{{u"kernel"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};

    /// A new login: same memory and system, new program.
    void restartProgram()
    {
        controller = std::make_unique<UpdateController>(backend.get(), memory.get());
        controller->setOptions(options);
        controller->start();
    }

    void allowUpgrades()
    {
        SystemAbilities abilities;
        abilities.systemUpgrade = true;
        controller->setAbilities(abilities);
        controller->setSystemVersion(u"45"_s);
    }

private Q_SLOTS:
    void init()
    {
        dir = std::make_unique<QTemporaryDir>();
        memory = std::make_unique<UpdateMemory>(dir->filePath(u"state"_s));
        options = {};
        backend = std::make_unique<FakeBackend>(1);
        controller = std::make_unique<UpdateController>(backend.get(), memory.get());
    }

    void cleanup()
    {
        controller.reset();
    }

    void nothingToDo()
    {
        controller->start();
        QTRY_VERIFY(!controller->busy() && memory->lastChecked().isValid());
        QCOMPARE(controller->state(), UpdateController::UpToDate);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check"_s}));
    }

    void downloadsAndSchedules()
    {
        backend->available = someUpdates;
        QSet<UpdateController::State> seen;
        connect(controller.get(), &UpdateController::stateChanged, this, [&] {
            seen.insert(controller->state());
        });
        controller->start();
        QSignalSpy ready(controller.get(), &UpdateController::readyToRestart);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(controller->scheduled());
        QCOMPARE(ready.size(), 0); // an ordinary restart will do
        // Would cause a needless notification.
        QVERIFY(!seen.contains(UpdateController::UpdatesAvailable));
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check"_s, u"stage"_s, u"schedule unattended"_s}));
    }

    void passiveOnlyTells()
    {
        options.mode = UpdateOptions::Passive;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check"_s}));

        // Every step is the user's.
        controller->download();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());
        QCOMPARE(backend->calls.last(), u"stage interactive"_s);
        QSignalSpy ready(controller.get(), &UpdateController::readyToRestart);
        controller->installAtNextRestart();
        QTRY_COMPARE(ready.size(), 1);
        QVERIFY(controller->scheduled());
        controller->setOptions(options); // which changes nothing
        QVERIFY(!controller->busy() && controller->scheduled());
    }

    void turnedOff()
    {
        options.enabled = false;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Disabled);
        controller->checkNow();
        controller->setOptions(options);
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::Disabled);
        QCOMPARE(QSet(backend->calls.cbegin(), backend->calls.cend()), QSet{u"status"_s});

        options.enabled = true;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
    }

    void turningOffCancelsTheInstall()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        options.enabled = false;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Disabled);
        QVERIFY(!backend->offline.scheduled);
        QVERIFY(controller->updates().isEmpty());

        // Another program may still schedule something. That is shown, but not touched.
        backend->offline.scheduled = true;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(backend->offline.scheduled);
        backend->offline.scheduled = false;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Disabled);
    }

    void turningOffWhileBusy_data()
    {
        QTest::addColumn<QString>("during");
        QTest::newRow("check") << u"check"_s;
        QTest::newRow("download") << u"stage"_s;
        QTest::newRow("schedule") << u"schedule unattended"_s;
    }

    void turningOffWhileBusy()
    {
        QFETCH(QString, during);
        controller.reset();
        backend = std::make_unique<FakeBackend>(100);
        controller = std::make_unique<UpdateController>(backend.get(), memory.get());
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(backend->calls.last(), during);
        QVERIFY(controller->busy());
        options.enabled = false;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Disabled);
        QVERIFY(!backend->offline.scheduled);
    }

    void turningOffCancelsAnUpgrade()
    {
        allowUpgrades();
        backend->offline.upgradeTo = u"46"_s;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToUpgrade);
        controller->upgradeAtNextRestart();
        QTRY_VERIFY(!controller->busy() && controller->upgradeScheduled());
        options.enabled = false;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Disabled);
        QVERIFY(!backend->offline.upgradeScheduled);
        QVERIFY(!backend->calls.contains(u"check cached"_s));
    }

    void notThisTime()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        controller->cancelInstallAtNextRestart();
        QTRY_VERIFY(!controller->busy() && !controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(controller->skipsNextRestart());

        // Neither newer updates nor a new login change that.
        backend->available[0].version = u"3"_s;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());

        // After the restart, the next one may install them.
        memory->setSkippedInBoot(u"an earlier boot"_s);
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
    }

    void pauseCancels()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        controller->pause(7);
        QTRY_VERIFY(!controller->busy() && !controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::Paused);
        QVERIFY(!backend->offline.scheduled);
        controller->resume();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
    }

    void schedulingRefused()
    {
        backend->available = someUpdates;
        connect(backend.get(), &UpdateBackend::staged, this, [this] {
            backend->failNext = u"not allowed"_s;
        });
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());
        QCOMPARE(backend->calls.count(u"schedule unattended"_s), 1);
        // The user can still do it.
        controller->installAtNextRestart();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(backend->calls.last(), u"schedule"_s);
    }

    void failedCheckKeepsTheOldList()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QVERIFY(!backend->checkedByUser);
        QVERIFY(!controller->checkFailed());
        const int count = controller->updateCount();
        QVERIFY(count > 0);
        const QDateTime last = controller->lastChecked();
        backend->failNext = u"no network"_s;
        controller->checkNow();
        QTRY_COMPARE(controller->state(), UpdateController::Error);
        QVERIFY(backend->checkedByUser);
        QVERIFY(controller->checkFailed());
        QCOMPARE(controller->updateCount(), count);
        QCOMPARE(controller->lastChecked(), last);
        QTRY_VERIFY(!controller->busy());
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && !controller->checkFailed());
    }

    void laterCheckClearsTheError_data()
    {
        QTest::addColumn<bool>("repositoriesRead");
        QTest::newRow("only the look failed") << true;
        QTest::newRow("no network") << false;
    }

    void laterCheckClearsTheError()
    {
        QFETCH(bool, repositoriesRead);
        controller->start();
        QTRY_VERIFY(!controller->busy());
        const QDateTime before = controller->lastChecked();
        backend->available = someUpdates;
        backend->failNext = u"did not work"_s;
        backend->failAfterRefresh = repositoriesRead;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->checkFailed());
        // PackageKit announces every refresh, also one that has failed.
        Q_EMIT backend->changedElsewhere();
        QVERIFY(controller->busy());
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), repositoriesRead ? UpdateController::RestartToInstall : UpdateController::Error);
        QCOMPARE(controller->lastChecked() > before, repositoriesRead);
        QVERIFY(controller->updateCount() > 0);
    }

    void failedCheckKeepsSchedule()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        backend->offline.scheduled = false; // the check had got that far
        backend->failNext = u"no network"_s;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::Error);
        QVERIFY(!controller->skipsNextRestart());
    }

    void doesNotRepeatAFailedInstall()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        memory->setScheduledInBoot(u"an earlier boot"_s);
        backend->offline = {};
        backend->offline.lastInstall = OfflineStatus::Failed;
        restartProgram();
        QTRY_COMPARE(controller->state(), UpdateController::Error);
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());
        // Other updates may work.
        backend->available[0].version = u"3"_s;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
    }

    void scheduleAndCancel()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QSignalSpy ready(controller.get(), &UpdateController::readyToRestart);
        controller->installAtNextRestart(true);
        QTRY_COMPARE(ready.size(), 1);
        QVERIFY(controller->scheduled());
        QCOMPARE(backend->calls.last(), u"schedule poweroff"_s);
        controller->cancelInstallAtNextRestart();
        QTRY_VERIFY(!controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
    }

    void doesNotDownloadTheSameUpdatesTwice()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        backend->calls.clear();
        restartProgram();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached"_s}));
    }

    void downloadsAgainWhenUpdatesChange()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        backend->available[0].version = u"3"_s;
        controller->checkNow();
        QTRY_COMPARE(backend->calls.count(u"stage interactive"_s), 1);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
    }

    void replacesOnlyWhatItScheduled()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        backend->calls.clear();
        backend->available[0].version = u"3"_s;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(backend->calls, QStringList({u"check"_s, u"stage interactive"_s, u"schedule unattended"_s}));

        // Another program prepares and schedules something else.
        backend->offline.staged = false;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        backend->calls.clear();
        backend->available[0].version = u"4"_s;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"check"_s}));
        QVERIFY(controller->scheduled());
        controller->pause(1);
        QVERIFY(!controller->busy() && backend->offline.scheduled);
    }

    void noticesDroppedDownloads()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        controller->installAtNextRestart();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());

        // Still there: nothing else happens.
        backend->calls.clear();
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s}));
        QVERIFY(controller->scheduled());

        // Another program installed something.
        backend->calls.clear();
        backend->offline = {};
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && backend->calls.contains(u"stage"_s));
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached"_s, u"stage"_s, u"schedule unattended"_s}));
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(controller->scheduled());

        // Somebody cancelled the install, but nothing else.
        backend->calls.clear();
        backend->offline.scheduled = false;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s}));
        QVERIFY(!controller->scheduled());
        QVERIFY(controller->skipsNextRestart());
        QVERIFY(memory->scheduledInBoot().isEmpty());
    }

    void reportsOfflineInstall()
    {
        memory->setScheduledInBoot(u"an earlier boot"_s);
        memory->setStagedFingerprint(u"whatever was staged"_s);
        memory->setLastChecked(QDateTime::currentDateTime());
        QSignalSpy installed(controller.get(), &UpdateController::updatesInstalled);
        controller->start();
        QTRY_COMPARE(installed.size(), 1);
        QCOMPARE(installed[0][0].value<UpdateController::Outcome>(), UpdateController::InstalledOffline);
        QCOMPARE(controller->state(), UpdateController::UpToDate);
        QVERIFY(memory->scheduledInBoot().isEmpty());
    }

    void noticesSkippedOfflineInstall()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        controller->installAtNextRestart();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        memory->setScheduledInBoot(u"an earlier boot"_s);
        backend->offline = {}; // no longer scheduled, yet the same updates are still available
        restartProgram();
        QTRY_COMPARE(controller->state(), UpdateController::Error);
    }

    void reportsWhatThePackageManagerSays_data()
    {
        QTest::addColumn<bool>("ours");
        QTest::addColumn<OfflineStatus::LastInstall>("result");
        QTest::addColumn<UpdateController::State>("state");
        QTest::addColumn<int>("notifications");

        QTest::newRow("worked") << true << OfflineStatus::Succeeded << UpdateController::UpToDate << 1;
        QTest::newRow("failed") << true << OfflineStatus::Failed << UpdateController::Error << 0;
        QTest::newRow("another program's") << false << OfflineStatus::Failed << UpdateController::UpToDate << 0;
    }

    void reportsWhatThePackageManagerSays()
    {
        QFETCH(bool, ours);
        QFETCH(OfflineStatus::LastInstall, result);
        QFETCH(UpdateController::State, state);
        QFETCH(int, notifications);

        if (ours) {
            memory->setScheduledInBoot(u"an earlier boot"_s);
        }
        backend->offline.lastInstall = result;
        backend->offline.lastError = u"the disk is full"_s;
        QSignalSpy installed(controller.get(), &UpdateController::updatesInstalled);
        controller->start();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), state);
        QCOMPARE(controller->errorText().contains(u"the disk is full"_s), state == UpdateController::Error);
        QCOMPARE(installed.size(), notifications);
        // Told once; the other program may still want its result.
        QCOMPARE(backend->offline.lastInstall, ours ? OfflineStatus::Unknown : result);
    }

    void forgetsWhatDnfPrepared()
    {
        const QString file = dir->filePath(u"old"_s);
        {
            QSettings old(file, QSettings::IniFormat);
            old.setValue("scheduledInBoot", u"an earlier boot"_s);
            old.setValue("stagedFingerprint", u"whatever was staged"_s);
            old.setValue("announcedRelease", u"46"_s);
        }
        UpdateMemory upgraded(file);
        QVERIFY(upgraded.scheduledInBoot().isEmpty());
        QVERIFY(upgraded.stagedFingerprint().isEmpty());
        QCOMPARE(upgraded.announcedRelease(), u"46"_s);
        upgraded.setScheduledInBoot(u"this boot"_s);
        QCOMPARE(UpdateMemory(file).scheduledInBoot(), u"this boot"_s);
    }

    void looksAgainAfterOtherPrograms()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);

        // Discover schedules an install.
        backend->offline.scheduled = true;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        // ... and cancels it.
        backend->offline.scheduled = false;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && !controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);

        // dnf installs everything.
        backend->offline = {};
        backend->available.clear();
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpToDate);
        QCOMPARE(backend->calls.last(), u"check cached"_s);
    }

    void pauseStopsChecks()
    {
        memory->setPausedUntil(QDateTime::currentDateTime().addDays(1));
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::Paused);
        QCOMPARE(backend->calls, QStringList({u"status"_s}));
        controller->resume();
        QTRY_COMPARE(controller->state(), UpdateController::UpToDate);
        QTRY_COMPARE(backend->calls.last(), u"check"_s);
    }

    void waitsForTheInterval()
    {
        const QDateTime last = QDateTime::currentDateTime().addSecs(-3600);
        memory->setLastChecked(last);
        controller->start();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached"_s}));
        QCOMPARE(memory->lastChecked(), last);
    }

    void updatesBeforeTheNextCheckWait_data()
    {
        QTest::addColumn<UpdateOptions::Mode>("mode");
        QTest::newRow("passive") << UpdateOptions::Passive;
        QTest::newRow("automatic") << UpdateOptions::Automatic;
        QTest::newRow("forceful") << UpdateOptions::Forceful;
    }

    void updatesBeforeTheNextCheckWait()
    {
        QFETCH(UpdateOptions::Mode, mode);
        options.mode = mode;
        controller->setOptions(options);
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpToDate);
        QVERIFY(!controller->waiting());

        // PackageKit has renewed its lists by itself.
        const QDateTime last = QDateTime::currentDateTime().addDays(-2);
        memory->setLastChecked(last);
        backend->available = someUpdates;
        backend->calls.clear();
        restartProgram();
        QSet<UpdateController::State> seen;
        connect(controller.get(), &UpdateController::stateChanged, this, [&] {
            seen.insert(controller->state());
        });
        QTRY_VERIFY(!controller->busy());
        QVERIFY(controller->waiting());
        QCOMPARE(controller->updateCount(), 1);
        QCOMPARE(controller->nextCheck(), last.addDays(7));
        Q_EMIT backend->changedElsewhere();
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy());
        QVERIFY(controller->waiting());
        QCOMPARE(seen, QSet{UpdateController::UpToDate}); // or there would be a notification
        QCOMPARE(QSet(backend->calls.cbegin(), backend->calls.cend()), QSet({u"status"_s, u"check cached"_s}));
        QCOMPARE(memory->lastChecked(), last);

        // The check becomes due.
        memory->setLastChecked(last.addDays(-6));
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && !controller->waiting());
        QCOMPARE(controller->state(), mode == UpdateOptions::Passive ? UpdateController::UpdatesAvailable : UpdateController::RestartToInstall);
        QCOMPARE(controller->scheduled(), mode != UpdateOptions::Passive);
        QVERIFY(memory->lastChecked() > last);
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QVERIFY(!controller->waiting());
    }

    void downloadingNowCountsAsACheck()
    {
        controller->start();
        QTRY_VERIFY(!controller->busy());
        const QDateTime last = QDateTime::currentDateTime().addDays(-2);
        memory->setLastChecked(last);
        backend->available = someUpdates;
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->waiting());

        // One that fails does not.
        controller->download();
        QCOMPARE(controller->state(), UpdateController::Downloading);
        backend->failNext = u"no network"_s;
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Error);
        QCOMPARE(memory->lastChecked(), last);

        backend->calls.clear();
        controller->download();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(backend->calls, QStringList({u"stage interactive"_s, u"schedule unattended"_s}));
        QVERIFY(!controller->waiting());
        QVERIFY(memory->lastChecked() > last.addDays(1));
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
    }

    void newerUpdatesDoNotReplacePreparedOnes()
    {
        backend->available = {{u"kernel"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, {}, true}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        backend->available = {{u"kernel"_s, u"3"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, u"The kernel"_s}, {u"vim"_s, u"1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};
        backend->calls.clear();
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        QCOMPARE(controller->updateCount(), 1);
        QCOMPARE(controller->securityCount(), 1);
        const QVariantMap shown = controller->updates().first().toMap();
        QCOMPARE(shown.value(u"version"_s).toString(), u"2"_s);
        QCOMPARE(shown.value(u"description"_s).toString(), u"The kernel"_s);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached"_s}));

        // The next real check takes the newer ones.
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(controller->updateCount(), 2);
        QCOMPARE(backend->calls.count(u"stage interactive"_s), 1);
    }

    void earlyUpdatesComeAlong()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        // Another program drops the downloads, and there is one more update by now.
        backend->offline = {};
        backend->available.append({u"vim"_s, u"1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s});
        Q_EMIT backend->changedElsewhere();
        QVERIFY(controller->busy());
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(controller->updateCount(), 2);
    }

    void olderVersionsDidNotRememberWhatTheyFound_data()
    {
        QTest::addColumn<bool>("prepared");
        QTest::newRow("nothing prepared") << false;
        QTest::newRow("prepared") << true;
    }

    void olderVersionsDidNotRememberWhatTheyFound()
    {
        QFETCH(bool, prepared);
        backend->available = prepared ? someUpdates : QList<PendingUpdate>();
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled() == prepared);
        controller.reset();
        memory.reset();
        {
            QSettings store(dir->filePath(u"state"_s), QSettings::IniFormat);
            QVERIFY(store.contains("knownUpdates"));
            store.remove("knownUpdates");
        }
        memory = std::make_unique<UpdateMemory>(dir->filePath(u"state"_s));
        const PendingUpdate vim{u"vim"_s, u"1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s};
        if (!prepared) {
            backend->available = {vim};
        }
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->scheduled(), prepared);
        QCOMPARE(controller->waiting(), !prepared);

        // They are installed during a restart, and others come out right after.
        if (prepared) {
            memory->setScheduledInBoot(u"an earlier boot"_s);
            backend->offline = {};
            backend->offline.lastInstall = OfflineStatus::Succeeded;
            backend->available = {vim};
            restartProgram();
            QTRY_VERIFY(!controller->busy());
            QVERIFY(controller->waiting());
        }
        QCOMPARE(controller->state(), UpdateController::UpToDate);
    }

    void installWithoutAResult_data()
    {
        QTest::addColumn<bool>("installed");
        QTest::newRow("installed") << true;
        QTest::newRow("not installed") << false;
    }

    /// The package manager does not say how the install went, and there are newer updates by now.
    void installWithoutAResult()
    {
        QFETCH(bool, installed);
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        const QDateTime last = memory->lastChecked();
        memory->setScheduledInBoot(u"an earlier boot"_s);
        backend->offline = {};
        const PendingUpdate vim{u"vim"_s, u"1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s};
        backend->available = installed ? QList{vim} : someUpdates + QList{vim};
        restartProgram();
        QSignalSpy told(controller.get(), &UpdateController::updatesInstalled);
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(told.size(), installed ? 1 : 0);
        QCOMPARE(controller->state(), installed ? UpdateController::UpToDate : UpdateController::Error);
        QCOMPARE(controller->waiting(), installed);
        QCOMPARE(memory->lastChecked(), last);
    }

    void remembersUpdatesFromTheLastSession()
    {
        options.mode = UpdateOptions::Passive;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::UpdatesAvailable);
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::UpdatesAvailable);
    }

    void appliesOptionsAtOnce()
    {
        options.mode = UpdateOptions::Passive;
        controller->setOptions(options);
        QVERIFY(backend->calls.isEmpty()); // nothing happens before start()
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);

        options.mode = UpdateOptions::Automatic;
        controller->setOptions(options);
        QCOMPARE(controller->state(), UpdateController::Downloading);
        QTRY_VERIFY(!controller->busy() && controller->scheduled());

        // Back again: only the user decides what a restart does.
        options.mode = UpdateOptions::Passive;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && !controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(!controller->skipsNextRestart());
        options.mode = UpdateOptions::Forceful;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        QCOMPARE(backend->calls.count(u"stage"_s), 1);
    }

    void checkFrequency_data()
    {
        QTest::addColumn<UpdateOptions::Frequency>("frequency");
        QTest::addColumn<int>("days"); // since the last check
        QTest::addColumn<bool>("sameBoot");
        QTest::addColumn<bool>("due");
        QTest::newRow("restarted") << UpdateOptions::EachRestart << 0 << false << true;
        QTest::newRow("not restarted") << UpdateOptions::EachRestart << 60 << true << false;
        QTest::newRow("same day") << UpdateOptions::Daily << 0 << false << false;
        QTest::newRow("next day") << UpdateOptions::Daily << 1 << true << true;
        QTest::newRow("same week") << UpdateOptions::Weekly << 6 << false << false;
        QTest::newRow("next week") << UpdateOptions::Weekly << 7 << true << true;
        QTest::newRow("same month") << UpdateOptions::Monthly << 27 << false << false;
        QTest::newRow("next month") << UpdateOptions::Monthly << 31 << true << true;
    }

    void checkFrequency()
    {
        QFETCH(UpdateOptions::Frequency, frequency);
        QFETCH(int, days);
        QFETCH(bool, sameBoot);
        QFETCH(bool, due);
        controller->start();
        QTRY_VERIFY(!controller->busy()); // remembers this boot
        QVERIFY(!memory->checkedInBoot().isEmpty());
        if (!sameBoot) {
            memory->setCheckedInBoot(u"an earlier boot"_s);
        }
        memory->setLastChecked(QDateTime::currentDateTime().addDays(-days).addSecs(-60));
        options.checkFrequency = frequency;
        backend->calls.clear();
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls.last(), due ? u"check"_s : u"check cached"_s);
        QCOMPARE(memory->lastChecked().secsTo(QDateTime::currentDateTime()) < 60, due);
    }

    void moreFrequentChecksStartAtOnce()
    {
        memory->setLastChecked(QDateTime::currentDateTime().addDays(-2));
        controller->start();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls.last(), u"check cached"_s);
        options.checkFrequency = UpdateOptions::Daily;
        controller->setOptions(options);
        QTRY_COMPARE(backend->calls.last(), u"check"_s);
    }

    void countsSecurityFixes()
    {
        backend->available = {{u"a"_s, {}, {}, {}, u"Upgrade"_s, {}, true}, {u"b"_s, {}, {}, {}, u"Upgrade"_s}, {u"c"_s, {}, {}, {}, u"Upgrade"_s, {}, true}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->updateCount() == 3);
        QCOMPARE(controller->securityCount(), 2);
        QVERIFY(controller->updates().first().toMap().value(u"security"_s).toBool());
    }

    void errors()
    {
        controller->start();
        QTRY_VERIFY(!controller->busy() && memory->lastChecked().isValid());
        backend->failNext = u"no network"_s;
        controller->checkNow();
        QTRY_COMPARE(controller->state(), UpdateController::Error);
        QCOMPARE(controller->errorText(), u"no network"_s);
        controller->checkNow();
        QTRY_COMPARE(controller->state(), UpdateController::UpToDate);
    }

    void explainsAFailedRestart()
    {
        const PendingUpdate vim{u"vim"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s};
        backend->available = someUpdates + QList{vim};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
        memory->setScheduledInBoot(u"an earlier boot"_s);
        backend->offline = {};
        backend->offline.lastInstall = OfflineStatus::Failed;
        backend->offline.lastError = u"file conflict"_s;
        backend->facts.installedKnown = true;
        backend->facts.installed = {{u"kernel.x86_64"_s, {u"1"_s}}, {u"vim.x86_64"_s, {u"2"_s}}};
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Error);
        QCOMPARE(backend->investigatedContext.task, FailureContext::InstallDuringRestart);
        QCOMPARE(backend->investigatedContext.attempted.size(), 2); // remembered from before the restart
        QVERIFY(controller->failureReport().contains(u"file conflict"_s));
        QVERIFY(controller->failureReport().contains(u"kernel"_s));
        QCOMPARE(controller->updateCount(), 1); // only what is still missing

        // The package manager may say that packages have changed. That must not hide the error.
        backend->available = someUpdates;
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::Error);

        // The package that failed is downloaded again, but not tried again by itself.
        const QString report = controller->failureReport();
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());
        // The report can still be read, also after a new login.
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QCOMPARE(controller->failureReport(), report);
    }

    void unsupportedSystem()
    {
        SystemAbilities abilities;
        abilities.problem = SystemAbilities::NoUpdates;
        controller->setAbilities(abilities);
        controller->start();
        controller->checkNow();
        QCOMPARE(controller->state(), UpdateController::Error);
        QVERIFY(!controller->errorText().isEmpty());
        QVERIFY(backend->calls.isEmpty());
    }

    void withoutInstallsDuringRestart()
    {
        SystemAbilities abilities;
        abilities.installDuringRestart = false;
        controller->setAbilities(abilities);
        controller->setOptions(abilities.limited(options));
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->download();
        QVERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check"_s}));
    }

    void upgradesTheSystemOnlyWhenAsked()
    {
        allowUpgrades();
        backend->enabledRepositories = QStringList{u"Main"_s};
        backend->upgrade = {{u"a"_s, u"2"_s, u"x86_64"_s, u"main"_s, u"Upgrade"_s}, {u"b"_s, u"1"_s, u"x86_64"_s, u"main"_s, u"Remove"_s}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->readyToUpgradeSystem());
        QCOMPARE(controller->repositories(), backend->enabledRepositories);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check"_s}));

        backend->calls.clear();
        controller->downloadUpgrade(u"46"_s);
        QTRY_COMPARE(controller->state(), UpdateController::Downloading);
        QCOMPARE(controller->upgradeVersion(), u"46"_s);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToUpgrade);
        QCOMPARE(controller->updates().first().toMap().value(u"name"_s).toString(), u"b"_s); // removals first
        QVERIFY(!controller->upgradeScheduled());
        QCOMPARE(backend->calls, QStringList({u"check"_s, u"upgrade 46"_s}));

        // Nothing else may use the package manager now.
        backend->available = someUpdates;
        backend->calls.clear();
        memory->setLastChecked({});
        controller->setOptions(options);
        controller->pause(1);
        controller->resume();
        controller->download();
        QVERIFY(!controller->busy());
        controller->checkNow();
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(backend->calls, QStringList({u"status"_s}));
        QCOMPARE(controller->state(), UpdateController::RestartToUpgrade);
        QCOMPARE(controller->updates().size(), 2);

        QSignalSpy ready(controller.get(), &UpdateController::readyToRestart);
        controller->upgradeAtNextRestart();
        QTRY_COMPARE(ready.size(), 1);
        QVERIFY(controller->upgradeScheduled() && !controller->scheduled());

        // After the restart. The old packages' updates are no longer there.
        backend->available.clear();
        backend->offline = {};
        backend->offline.lastInstall = OfflineStatus::Succeeded;
        memory->setUpgrade(u"an earlier boot"_s, u"46"_s);
        controller = std::make_unique<UpdateController>(backend.get(), memory.get());
        allowUpgrades();
        controller->setSystemVersion(u"46"_s);
        QSignalSpy installed(controller.get(), &UpdateController::updatesInstalled);
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpToDate);
        QCOMPARE(installed.size(), 1);
        QCOMPARE(installed.first().first().value<UpdateController::Outcome>(), UpdateController::UpgradedSystem);
        QVERIFY(memory->upgradeInBoot().isEmpty());
    }

    void updatesComeBeforeAnUpgrade()
    {
        allowUpgrades();
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->readyToUpgradeSystem());
        backend->available = someUpdates; // which came out just now
        backend->calls.clear();
        controller->downloadUpgrade(u"46"_s);
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->readyToUpgradeSystem());
        controller->downloadUpgrade(u"46"_s);
        QVERIFY(!controller->busy());
        QVERIFY(!backend->calls.contains(u"upgrade 46"_s));
    }

    void noUpgradeWhereItDoesNotWork()
    {
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpToDate);
        QVERIFY(!controller->canUpgradeSystem());
        controller->downloadUpgrade(u"46"_s);
        QVERIFY(!controller->busy());
    }

    void cancelsAnUpgrade()
    {
        allowUpgrades();
        backend->offline.upgradeTo = u"46"_s; // prepared before the last login, or by another program
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToUpgrade);
        QCOMPARE(backend->calls, QStringList({u"status"_s}));
        controller->cancelUpgrade();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QCOMPARE(controller->updateCount(), someUpdates.size());
        QVERIFY(backend->calls.contains(u"cancel upgrade"_s));
    }

    void noticesThatAnUpgradeWasCancelled()
    {
        allowUpgrades();
        backend->offline.upgradeTo = u"46"_s;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToUpgrade);
        backend->offline = {};
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpToDate);
    }

    void failedUpgradeDownload()
    {
        allowUpgrades();
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->readyToUpgradeSystem());
        controller->downloadUpgrade(u"46"_s);
        QTRY_COMPARE(controller->state(), UpdateController::Downloading);
        backend->failNext = u"nothing provides b"_s;
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Error);
        QCOMPARE(backend->investigatedContext.task, FailureContext::DownloadUpgrade);
        QCOMPARE(backend->investigatedContext.version, u"46"_s);
        QVERIFY(controller->failureReport().contains(u"nothing provides b"_s));
        QVERIFY(controller->readyToUpgradeSystem()); // to try again
    }

    void failedUpgradeDuringRestart_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("clears");
        QTest::newRow("still old") << u"45"_s << true;
        QTest::newRow("half done") << u"46"_s << true;
        QTest::newRow("no network") << u"45"_s << false;
    }

    void failedUpgradeDuringRestart()
    {
        QFETCH(QString, version);
        QFETCH(bool, clears);
        allowUpgrades();
        controller->setSystemVersion(version);
        memory->setUpgrade(u"an earlier boot"_s, u"46"_s);
        backend->offline.upgradeTo = u"46"_s; // PackageKit leaves this behind
        backend->offline.lastInstall = OfflineStatus::Failed;
        backend->offline.lastError = u"no space"_s;
        if (!clears) {
            connect(backend.get(), &UpdateBackend::offlineStatus, this, [this] {
                backend->failNext = u"no network"_s;
            });
        }
        QSignalSpy installed(controller.get(), &UpdateController::updatesInstalled);
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Error);
        QCOMPARE(installed.size(), 0);
        QCOMPARE(backend->investigatedContext.task, FailureContext::UpgradeDuringRestart);
        QVERIFY(controller->errorText().contains(u"no space"_s));
        QCOMPARE(controller->readyToUpgradeSystem(), clears);
        QVERIFY(memory->failureReport().contains(u"no space"_s));
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == (clears ? UpdateController::UpToDate : UpdateController::RestartToUpgrade));
    }
};

QTEST_GUILESS_MAIN(ControllerTest)
#include "controllertest.moc"
