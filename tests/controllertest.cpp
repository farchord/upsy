// SPDX-License-Identifier: GPL-2.0-or-later
#include "fakebackend.h"
#include "restartpackages.h"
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

    void waitsForTheUserInOtherModes()
    {
        options.installMode = UpdateOptions::Smart;
        options.restartPackages = QStringList{u"special"_s};
        controller->setOptions(options);
        backend->available = {{u"vim"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        QVERIFY(!backend->offline.scheduled);
        // Something that needs a restart joins them.
        backend->available.append(someUpdates);
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->scheduled());

        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && !controller->scheduled());
        QCOMPARE(controller->state(), UpdateController::UpdatesAvailable);
        QVERIFY(!controller->skipsNextRestart());
        options.installMode = UpdateOptions::OnRestart;
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && controller->scheduled());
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

    void respectsManualDownload()
    {
        options.autoDownload = false;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->download();
        QCOMPARE(controller->state(), UpdateController::Downloading);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QCOMPARE(backend->calls.last(2), QStringList({u"stage interactive"_s, u"schedule unattended"_s}));
        QVERIFY(controller->scheduled());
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
            old.setValue("securityOnly", true);
        }
        UpdateMemory upgraded(file);
        QVERIFY(upgraded.scheduledInBoot().isEmpty());
        QVERIFY(upgraded.stagedFingerprint().isEmpty());
        QVERIFY(upgraded.securityOnly());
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

    void installNow_data()
    {
        using Restart = PendingUpdate::Restart;
        QTest::addColumn<QString>("name");
        QTest::addColumn<Restart>("flag");
        QTest::addColumn<QStringList>("outdated");
        QTest::addColumn<UpdateController::State>("state");
        QTest::addColumn<bool>("logOut");
        QTest::addColumn<QStringList>("programs");

        const QStringList none;
        QTest::newRow("nothing") << u"vim"_s << Restart::Unknown << none << UpdateController::UpToDate << false << none;
        QTest::newRow("listed") << u"kernel-core"_s << Restart::Unknown << none << UpdateController::RestartToFinish << false << none;
        QTest::newRow("reboot flag") << u"vim"_s << Restart::System << none << UpdateController::RestartToFinish << false << none;
        QTest::newRow("listed for the session") << u"plasma-workspace"_s << Restart::Unknown << none << UpdateController::AppsNeedRestart << true << none;
        QTest::newRow("log out flag") << u"vim"_s << Restart::Session << none << UpdateController::AppsNeedRestart << true << none;
        QTest::newRow("program flag") << u"vim"_s << Restart::Application << none << UpdateController::AppsNeedRestart << false << QStringList{u"vim"_s};
        QTest::newRow("program found") << u"vim"_s << Restart::Unknown << QStringList{u"org.kde.kate"_s} << UpdateController::AppsNeedRestart << false
                                       << QStringList{u"org.kde.kate"_s};
        QTest::newRow("package manager") << u"dnf5"_s << Restart::Unknown << none << UpdateController::UpToDate << false << none;
        QTest::newRow("a lesser flag than the list") << u"glibc"_s << Restart::Application << none << UpdateController::RestartToFinish << false
                                                     << QStringList{u"glibc"_s};
    }

    void installNow()
    {
        QFETCH(QString, name);
        QFETCH(PendingUpdate::Restart, flag);
        QFETCH(QStringList, outdated);
        QFETCH(UpdateController::State, state);
        QFETCH(bool, logOut);
        QFETCH(QStringList, programs);

        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        backend->available = {{name, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, flag}};
        backend->outdated = outdated;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        QSignalSpy installed(controller.get(), &UpdateController::updatesInstalled);
        controller->installNow();
        QTRY_COMPARE(controller->state(), UpdateController::Installing);
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), state);
        QCOMPARE(controller->logOutNeeded(), logOut);
        QCOMPARE(controller->programsToRestart(), programs);
        QCOMPARE(installed.size(), state == UpdateController::UpToDate ? 1 : 0);
        controller->dismissAppsNeedRestart();
        QCOMPARE(controller->state(), state == UpdateController::RestartToFinish ? state : UpdateController::UpToDate);
    }

    void remembersNeededLogOut()
    {
        qputenv("XDG_SESSION_ID", "7");
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        backend->available = {{u"ibus"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, PendingUpdate::Restart::Session}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->installNow();
        QTRY_VERIFY(!controller->busy() && controller->logOutNeeded());
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::AppsNeedRestart);
        qputenv("XDG_SESSION_ID", "8");
        restartProgram();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::UpToDate);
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

    void userMayPreferOffline()
    {
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->download();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
    }

    void smart_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("action");
        QTest::addColumn<QStringList>("extra");
        QTest::addColumn<bool>("waits");

        QTest::newRow("program") << u"firefox"_s << u"Upgrade"_s << QStringList() << false;
        QTest::newRow("new dependency") << u"libreoffice-core"_s << u"Install"_s << QStringList() << false;
        QTest::newRow("kernel") << u"kernel-core"_s << u"Install"_s << QStringList() << true;
        QTest::newRow("glibc") << u"glibc"_s << u"Upgrade"_s << QStringList() << true;
        QTest::newRow("graphics") << u"akmod-nvidia"_s << u"Upgrade"_s << QStringList() << true;
        QTest::newRow("desktop") << u"plasma-workspace"_s << u"Upgrade"_s << QStringList() << true;
        QTest::newRow("only looks similar") << u"python3-pam"_s << u"Upgrade"_s << QStringList() << false;
        QTest::newRow("removal") << u"firefox"_s << u"Remove"_s << QStringList() << true;
        QTest::newRow("unknown action") << u"firefox"_s << u"Something new"_s << QStringList() << true;
        QTest::newRow("unknown name") << QString() << u"Upgrade"_s << QStringList() << true;
        QTest::newRow("user's choice") << u"firefox"_s << u"Upgrade"_s << QStringList{u"fire*"_s} << true;
        QTest::newRow("other choice") << u"firefox"_s << u"Upgrade"_s << QStringList{u"fire"_s, u" "_s} << false;
    }

    void smart()
    {
        QFETCH(QString, name);
        QFETCH(QString, action);
        QFETCH(QStringList, extra);
        QFETCH(bool, waits);

        options.installMode = UpdateOptions::Smart;
        options.restartPackages = extra;
        controller->setOptions(options);
        backend->available = {{u"vim-minimal"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}, {name, u"2"_s, u"x86_64"_s, u"updates"_s, action}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->updateCount() == 2);
        QCOMPARE(controller->state(), waits ? UpdateController::RestartToInstall : UpdateController::UpdatesAvailable);
        QCOMPARE(backend->calls.contains(u"stage"_s), waits);
        QCOMPARE(controller->restartReason().isEmpty(), !waits);
    }

    void smartFollowsTheFlags()
    {
        using Restart = PendingUpdate::Restart;
        auto reason = [](Restart flag) {
            return RestartPackages::firstMatch({{u"vim"_s, {}, {}, {}, u"Upgrade"_s, flag}}, {}, {});
        };
        QCOMPARE(reason(Restart::System), u"vim"_s);
        QCOMPARE(reason(Restart::Session), QString());
        QCOMPARE(reason(Restart::Application), QString());
        QCOMPARE(reason(Restart::Unknown), QString());
    }

    void smartReadsDnfConfiguration()
    {
        QDir root(dir->path());
        QVERIFY(root.mkpath(u"etc"_s) && root.mkpath(u"usr"_s));
        auto write = [&](const QString &name, const QByteArray &text) {
            QFile file(root.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        write(u"etc/a.conf"_s, "# comment\n\n  firefox  \n");
        write(u"usr/a.conf"_s, "vim-minimal\n"); // hidden by the one above
        write(u"usr/b.conf"_s, "docker-ce\n");
        write(u"usr/c.txt"_s, "emacs\n");
        const QStringList directories{root.filePath(u"etc"_s), root.filePath(u"usr"_s)};
        auto match = [&](const QString &name) {
            return RestartPackages::firstMatch({{name, {}, {}, {}, u"Upgrade"_s}}, {}, directories);
        };
        QCOMPARE(match(u"firefox"_s), u"firefox"_s);
        QCOMPARE(match(u"docker-ce"_s), u"docker-ce"_s);
        QCOMPARE(match(u"vim-minimal"_s), QString());
        QCOMPARE(match(u"emacs"_s), QString());
        QCOMPARE(match(u"comment"_s), QString());
    }

    void dailySecurityChecks()
    {
        const PendingUpdate other{u"vim"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s};
        const QDateTime last = QDateTime::currentDateTime().addDays(-2);
        memory->setLastChecked(last);
        memory->setSecurityChecked(last);
        memory->setSecurityOnly(true);
        options.checkIntervalHours = 24 * 7;
        controller->setOptions(options);
        controller->start();
        QTRY_VERIFY(!controller->busy());
        backend->calls.clear();
        backend->availableSecurity = someUpdates;
        backend->available = someUpdates + QList<PendingUpdate>{other};
        controller->setOptions(options); // looks at what is due
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QCOMPARE(backend->calls, QStringList({u"check security"_s, u"stage"_s, u"schedule unattended"_s}));
        QCOMPARE(controller->updateCount(), 1);
        QCOMPARE(memory->lastChecked(), last);

        // After a new login these are still the only ones, and not downloaded again.
        backend->calls.clear();
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached security"_s}));

        // The user asks for everything.
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->updateCount() == 2);
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
    }

    void noSecurityChecksIfTurnedOff()
    {
        const QDateTime last = QDateTime::currentDateTime().addDays(-2);
        memory->setLastChecked(last);
        options.checkIntervalHours = 24 * 7;
        options.dailySecurityChecks = false;
        controller->setOptions(options);
        controller->start();
        QTRY_VERIFY(!controller->busy());
        controller->setOptions(options);
        QTest::qWait(30);
        QCOMPARE(backend->calls, QStringList({u"status"_s, u"check cached"_s}));
    }

    void remembersNeededRestart()
    {
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::UpdatesAvailable);
        QTRY_VERIFY(!controller->busy());
        controller->installNow();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToFinish);
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->updatesKnown());
        QCOMPARE(controller->state(), UpdateController::RestartToFinish);
        memory->setRestartNeededInBoot(u"an earlier boot"_s);
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->updatesKnown());
        QCOMPARE(controller->state(), UpdateController::UpToDate);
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

    void remembersUpdatesFromTheLastSession()
    {
        options.autoDownload = false;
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
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        QVERIFY(backend->calls.isEmpty()); // nothing happens before start()
        backend->available = someUpdates;
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);

        // Offline updates need a download, which then starts by itself.
        options.installMode = UpdateOptions::OnRestart;
        controller->setOptions(options);
        QCOMPARE(controller->state(), UpdateController::Downloading);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);

        // Back again: the finished download is no reason to ask for a restart.
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        QTRY_COMPARE(controller->state(), UpdateController::UpdatesAvailable);
        options.installMode = UpdateOptions::OnRestart;
        controller->setOptions(options);
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        QCOMPARE(backend->calls.count(u"stage"_s), 1);
    }

    void scheduledUpdatesSurviveOptionChanges()
    {
        backend->available = someUpdates;
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::RestartToInstall);
        controller->installAtNextRestart();
        QTRY_VERIFY(controller->scheduled());
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        QVERIFY(controller->scheduled());
    }

    void shorterIntervalChecksAtOnce()
    {
        memory->setLastChecked(QDateTime::currentDateTime().addSecs(-2 * 3600));
        controller->start();
        QTRY_VERIFY(!controller->busy());
        options.checkIntervalHours = 1;
        controller->setOptions(options);
        QTRY_COMPARE(backend->calls.last(), u"check"_s);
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

    void explainsAFailedInstall()
    {
        options.installMode = UpdateOptions::RightAway;
        controller->setOptions(options);
        backend->available = {{u"glibc"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}, {u"vim"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        backend->facts.installedKnown = true;
        backend->facts.installed = {{u"glibc.x86_64"_s, {u"2"_s}}, {u"vim.x86_64"_s, {u"1"_s}}};
        backend->facts.log = u"a line from the log"_s;
        backend->failNext = u"scriptlet failed"_s;
        controller->installNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::Error);
        QCOMPARE(backend->investigatedContext.task, FailureContext::Install);
        QCOMPARE(backend->investigatedContext.attempted.size(), 2);
        QVERIFY(controller->errorText().contains(u"scriptlet failed"_s));
        QVERIFY(controller->errorText().contains(u"vim"_s));
        QCOMPARE(controller->updateCount(), 1); // only what is still missing
        const QString report = controller->failureReport();
        QVERIFY(report.contains(u"scriptlet failed"_s));
        QVERIFY(report.contains(u"a line from the log"_s));

        // The package manager soon says that packages have changed. That must not hide the error.
        backend->available.removeFirst();
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        QCOMPARE(controller->state(), UpdateController::Error);

        // The report can still be read after another check, and a new login.
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToFinish);
        restartProgram();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToFinish);
        QCOMPARE(controller->failureReport(), report);

        // Until an install works. What was installed at first still needs a restart.
        controller->installNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToFinish);
        QVERIFY(controller->failureReport().isEmpty());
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
        QCOMPARE(controller->updateCount(), 1);

        // The package that failed is downloaded again, but not tried again by itself.
        backend->available = someUpdates;
        controller->checkNow();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(!controller->scheduled());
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
        controller->installNow();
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
