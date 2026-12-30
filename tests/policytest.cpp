// SPDX-License-Identifier: GPL-2.0-or-later
#include "fakebackend.h"
#include "restartpolicy.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;

class FakeGuard : public RestartGuard
{
    Q_OBJECT
public:
    QDateTime since;
    QString reason;
    int asked = 0;

    void setLocked(bool locked, int millisecondsAgo = 0)
    {
        since = locked ? QDateTime::currentDateTime().addMSecs(-millisecondsAgo) : QDateTime();
        Q_EMIT lockedChanged();
    }
    QDateTime lockedSince() const override
    {
        return since;
    }
    void ask() override
    {
        ++asked;
        QMetaObject::invokeMethod(
            this,
            [this] {
                Q_EMIT answered(reason);
            },
            Qt::QueuedConnection);
    }
};

class PolicyTest : public QObject
{
    Q_OBJECT

    const RestartPolicy::Timing timing{.minute = 10, .countdown = 80, .snooze = 200, .grace = 0, .tick = 5};

    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<UpdateMemory> memory;
    std::unique_ptr<FakeBackend> backend;
    std::unique_ptr<UpdateController> controller;
    std::unique_ptr<FakeGuard> guard;
    std::unique_ptr<RestartPolicy> policy;
    UpdateOptions options;

    void apply()
    {
        controller->setOptions(options);
        policy->setOptions(options);
    }

    void create(const RestartPolicy::Timing &times)
    {
        policy.reset();
        controller = std::make_unique<UpdateController>(backend.get(), memory.get());
        policy = std::make_unique<RestartPolicy>(controller.get(), memory.get(), guard.get(), times);
        apply();
    }

    /// Updates are downloaded and wait for a restart.
    void wait()
    {
        apply();
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QVERIFY(memory->readySince().isValid());
    }

    void makeOverdue()
    {
        memory->setReadySince(QDateTime::currentDateTime().addDays(-1));
    }

private Q_SLOTS:
    void init()
    {
        dir = std::make_unique<QTemporaryDir>();
        memory = std::make_unique<UpdateMemory>(dir->filePath(u"state"_s));
        backend = std::make_unique<FakeBackend>(1);
        backend->available = {{u"kernel"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};
        guard = std::make_unique<FakeGuard>();
        options = {};
        options.lockedMinutes = options.readyMinutes = 10;
        create(timing);
    }

    void cleanup()
    {
        policy.reset();
        controller.reset();
    }

    void onlyTellsByDefault()
    {
        guard->setLocked(true);
        QSignalSpy announce(policy.get(), &RestartPolicy::announce);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        QVERIFY(!policy->mayAct());
        QVERIFY(!policy->deadline().isValid());
        makeOverdue();
        QTest::qWait(50);
        QCOMPARE(announce.size(), 0); // nobody is there to see it
        guard->setLocked(false);
        QTRY_COMPARE(announce.size(), 1);
        QTest::qWait(50);
        QCOMPARE(announce.size(), 1);
        QCOMPARE(act.size(), 0);
        QCOMPARE(guard->asked, 0);
    }

    void tellsOncePerCheck_data()
    {
        QTest::addColumn<UpdateOptions::Mode>("mode");
        QTest::newRow("passive") << UpdateOptions::Passive;
        QTest::newRow("automatic") << UpdateOptions::Automatic;
    }

    void tellsOncePerCheck()
    {
        QFETCH(UpdateOptions::Mode, mode);
        options.mode = mode;
        QSignalSpy first(policy.get(), &RestartPolicy::announce);
        apply();
        controller->start();
        QTRY_COMPARE(first.size(), 1);
        QTRY_VERIFY(!controller->busy());

        // Another login, a few days later.
        memory->setCheckedInBoot(u"an earlier boot"_s);
        create(timing);
        QSignalSpy announce(policy.get(), &RestartPolicy::announce);
        apply();
        controller->start();
        QTRY_VERIFY(!controller->busy());
        QTest::qWait(50);
        QCOMPARE(announce.size(), 0);

        // Another program drops the downloads, and there are more updates by now.
        backend->offline = {};
        backend->available.append({u"vim"_s, u"1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s});
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy() && controller->updateCount() == 2);
        QTest::qWait(50);
        QCOMPARE(announce.size(), 0);

        // The next check is due, and the user has still not installed anything.
        guard->setLocked(true);
        memory->setLastChecked(QDateTime::currentDateTime().addDays(-8));
        controller->setOptions(options);
        QTRY_VERIFY(!controller->busy() && memory->lastChecked().daysTo(QDateTime::currentDateTime()) < 1);
        guard->setLocked(false);
        QTRY_COMPARE(announce.size(), 1);
        QTRY_VERIFY(!controller->busy());
        QTest::qWait(50);
        QCOMPARE(announce.size(), 1);
        if (mode == UpdateOptions::Passive) {
            controller->download(); // which can take a while
            QTRY_COMPARE(announce.size(), 2);
        }
    }

    void passiveNeverRestarts()
    {
        options.mode = UpdateOptions::Passive;
        apply();
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->download();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        makeOverdue();
        guard->setLocked(true, 1000);
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
    }

    void turnedOffIsSilent()
    {
        options.enabled = false;
        QSignalSpy announce(policy.get(), &RestartPolicy::announce);
        apply();
        backend->offline.scheduled = true; // by another program
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        makeOverdue();
        guard->setLocked(true, 1000);
        guard->setLocked(false);
        QTest::qWait(50);
        QCOMPARE(announce.size() + guard->asked, 0);
    }

    void restartsWhenLocked()
    {
        options.mode = UpdateOptions::Forceful;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QSignalSpy started(policy.get(), &RestartPolicy::countdownStarted);
        wait();
        QVERIFY(policy->mayAct());
        makeOverdue();
        QTest::qWait(30);
        QCOMPARE(guard->asked, 0); // still there
        guard->setLocked(true);
        QTest::qWait(30);
        QCOMPARE(guard->asked, 0); // not for long enough
        QTRY_COMPARE(started.size(), 1);
        QVERIFY(guard->since.msecsTo(QDateTime::currentDateTime()) >= 100);
        QCOMPARE(act.size(), 0);
        QTRY_COMPARE(act.size(), 1);
        QVERIFY(guard->asked >= 2); // before and after the countdown
    }

    void comingBackStopsTheCountdown()
    {
        options.mode = UpdateOptions::Forceful;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QSignalSpy stopped(policy.get(), &RestartPolicy::countdownStopped);
        wait();
        guard->setLocked(true, 1000);
        QTRY_VERIFY(policy->countdownEnd().isValid());
        guard->setLocked(false);
        QCOMPARE(stopped.size(), 1);
        QVERIFY(!policy->countdownEnd().isValid());
        QTest::qWait(120);
        QCOMPARE(act.size(), 0);
        QVERIFY(!policy->countdownEnd().isValid());
        // Until the next time.
        guard->setLocked(true, 1000);
        QTRY_VERIFY(policy->countdownEnd().isValid());
    }

    void comingBackStartsTheCountdownOver()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        auto times = timing;
        times.countdown = 500;
        create(times);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        guard->setLocked(true);
        makeOverdue();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        const QDateTime end = policy->countdownEnd();
        QTest::qWait(40);
        guard->setLocked(false);
        QTRY_VERIFY(policy->countdownEnd().isValid());
        QVERIFY(policy->countdownEnd() >= end.addMSecs(40));
        QCOMPARE(act.size(), 0);
        QTRY_COMPARE(act.size(), 1);
    }

    void notThisTimeAlsoStopsForcefulRestarts()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        wait();
        controller->cancelInstallAtNextRestart();
        QTRY_VERIFY(!controller->busy() && controller->skipsNextRestart());
        makeOverdue();
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
    }

    void respectsReasonsAgainst()
    {
        options.mode = UpdateOptions::Forceful;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        guard->reason = u"a video"_s;
        wait();
        guard->setLocked(true, 1000);
        QTRY_VERIFY(guard->asked > 2);
        QVERIFY(!policy->countdownEnd().isValid());
        guard->reason.clear();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        guard->reason = u"a call that began during the countdown"_s;
        QTest::qWait(150);
        QCOMPARE(act.size(), 0);
    }

    void operationStopsTheCountdown()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        backend = std::make_unique<FakeBackend>(20);
        backend->available = {{u"kernel"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s}};
        create(timing);
        wait();
        makeOverdue();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        controller->installAtNextRestart();
        QVERIFY(controller->busy());
        QVERIFY(!policy->countdownEnd().isValid());
    }

    void postponesUpToThreeTimes()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        QCOMPARE(policy->deadline(), memory->readySince().addMSecs(100));
        makeOverdue();
        for (int left = 3; left > 0; --left) {
            QTRY_VERIFY(policy->countdownEnd().isValid());
            QCOMPARE(policy->snoozesLeft(), left);
            policy->snooze();
            QVERIFY(!policy->countdownEnd().isValid());
            QVERIFY(policy->deadline() > QDateTime::currentDateTime());
        }
        QCOMPARE(policy->snoozesLeft(), 0);
        QTRY_VERIFY(policy->countdownEnd().isValid());
        policy->snooze(); // none left
        QVERIFY(policy->countdownEnd().isValid());
        QTRY_COMPARE(act.size(), 1);
    }

    void readyTimeSurvivesNewLogins()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        options.readyMinutes = 100'000;
        wait();
        const QDateTime since = QDateTime::currentDateTime().addMSecs(-240);
        memory->setReadySince(since);
        create(timing);
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QCOMPARE(memory->readySince(), since);
    }

    void graceAfterLogin()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        auto slow = timing;
        slow.grace = 60'000;
        create(slow);
        wait();
        makeOverdue();
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
    }

    void pauseIsStronger()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        QSignalSpy announce(policy.get(), &RestartPolicy::announce);
        wait();
        announce.clear();
        backend->offline.staged = false; // another program's, which keeps the state while paused
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        controller->pause(1);
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        makeOverdue();
        memory->setLastChecked({}); // as if nothing had been announced
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
        QCOMPARE(announce.size(), 0);
    }

    void changingTheSettingStopsTheCountdown()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        makeOverdue();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        options.mode = UpdateOptions::Automatic;
        apply();
        QVERIFY(!policy->countdownEnd().isValid());
        QTest::qWait(120);
        QCOMPARE(act.size(), 0);
    }

    void choosingForcefulGivesTime()
    {
        wait();
        makeOverdue();
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        apply();
        QTRY_VERIFY(!controller->busy());
        QVERIFY(policy->deadline() > QDateTime::currentDateTime());
    }

    void cancelledRestartIsNotRepeatedAtOnce()
    {
        options.mode = UpdateOptions::Forceful;
        options.condition = UpdateOptions::WhenReady;
        auto times = timing;
        times.snooze = 1000;
        create(times);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        makeOverdue();
        QTRY_COMPARE(act.size(), 1); // and nothing comes of it
        QTest::qWait(300);
        QVERIFY(!policy->countdownEnd().isValid());
        QCOMPARE(act.size(), 1);
    }
};

QTEST_GUILESS_MAIN(PolicyTest)
#include "policytest.moc"
