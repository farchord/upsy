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
    bool isAway = false;
    QString reason;
    int asked = 0;

    void setAway(bool away)
    {
        isAway = away;
        Q_EMIT awayChanged();
    }
    bool away() const override
    {
        return isAway;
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

    // An "hour" is 10 ms, so a day is 240 ms.
    const RestartPolicy::Timing timing{.hour = 10, .awayCountdown = 80, .deadlineCountdown = 80, .snooze = 200, .grace = 0, .tick = 5};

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
        QVERIFY(memory->waitingSince().isValid());
    }

    void makeOverdue()
    {
        memory->setWaitingSince(QDateTime::currentDateTime().addDays(-1));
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
        options.activeFromHour = options.activeToHour = 0; // no active hours
        create(timing);
    }

    void cleanup()
    {
        policy.reset();
        controller.reset();
    }

    void onlyRemindsByDefault()
    {
        QSignalSpy remind(policy.get(), &RestartPolicy::remind);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QCOMPARE(policy->insistence(), UpdateOptions::Remind);
        wait();
        QCOMPARE(remind.size(), 0); // the state itself was already announced
        guard->setAway(true);
        makeOverdue();
        memory->setLastReminder(QDateTime::currentDateTime().addDays(-1));
        QTest::qWait(50);
        QCOMPARE(remind.size(), 0); // nobody is there to see it
        guard->setAway(false);
        QTRY_VERIFY(remind.size() >= 1);
        QCOMPARE(act.size(), 0);
        QCOMPARE(guard->asked, 0);
        QVERIFY(!policy->countdownEnd().isValid());
    }

    void remindsMoreOften()
    {
        QSignalSpy remind(policy.get(), &RestartPolicy::remind);
        wait();
        const QDateTime now = QDateTime::currentDateTime();
        // 13 "hours" after the last reminder: too early for new updates, late for old ones
        memory->setWaitingSince(now.addMSecs(-24 * 10));
        memory->setLastReminder(now.addMSecs(-13 * 10));
        QTest::qWait(20);
        QCOMPARE(remind.size(), 0);
        memory->setWaitingSince(now.addMSecs(-4 * 24 * 10));
        memory->setLastReminder(now.addMSecs(-13 * 10));
        QTRY_COMPARE(remind.size(), 1);
    }

    void quietIsQuiet()
    {
        options.insistence = UpdateOptions::Quiet;
        QSignalSpy remind(policy.get(), &RestartPolicy::remind);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        guard->setAway(true);
        guard->setAway(false);
        makeOverdue();
        memory->setLastReminder(QDateTime::currentDateTime().addDays(-1));
        QTest::qWait(50);
        QCOMPARE(remind.size() + act.size() + guard->asked, 0);
    }

    void actsWhenAway()
    {
        options.insistence = UpdateOptions::WhenAway;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QSignalSpy started(policy.get(), &RestartPolicy::countdownStarted);
        wait();
        makeOverdue();
        QTest::qWait(30);
        QCOMPARE(guard->asked, 0); // still there
        guard->setAway(true);
        QTRY_COMPARE(started.size(), 1);
        QVERIFY(policy->countdownEnd().isValid());
        QCOMPARE(act.size(), 0);
        QTRY_VERIFY(act.size() >= 1);
        QVERIFY(guard->asked >= 2); // before and after the countdown
    }

    void comingBackStopsTheCountdown()
    {
        options.insistence = UpdateOptions::WhenAway;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QSignalSpy stopped(policy.get(), &RestartPolicy::countdownStopped);
        wait();
        guard->setAway(true);
        QTRY_VERIFY(policy->countdownEnd().isValid());
        guard->setAway(false);
        QCOMPARE(stopped.size(), 1);
        QVERIFY(!policy->countdownEnd().isValid());
        QTest::qWait(120);
        QCOMPARE(act.size(), 0);
    }

    void respectsActiveHours()
    {
        const int hour = QTime::currentTime().hour();
        options.insistence = UpdateOptions::WhenAway;
        options.activeFromHour = hour;
        options.activeToHour = (hour + 2) % 24; // also covers the turn of the day
        wait();
        guard->setAway(true);
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
        options.activeFromHour = (hour + 2) % 24;
        options.activeToHour = (hour + 4) % 24;
        apply();
        QTRY_VERIFY(policy->countdownEnd().isValid());
    }

    void respectsReasonsAgainst()
    {
        options.insistence = UpdateOptions::WhenAway;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        guard->reason = u"a video"_s;
        wait();
        guard->setAway(true);
        QTRY_VERIFY(guard->asked > 2);
        QVERIFY(!policy->countdownEnd().isValid());
        guard->reason.clear();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        guard->reason = u"a call that began during the countdown"_s;
        QTest::qWait(150);
        QCOMPARE(act.size(), 0);
    }

    void neverDuringAnOperation()
    {
        options.insistence = UpdateOptions::Deadline;
        options.installMode = UpdateOptions::RightAway;
        options.autoDownload = false; // or it would install by itself
        backend = std::make_unique<FakeBackend>(40);
        backend->available = {{u"vim"_s, u"2"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s, PendingUpdate::Restart::System}};
        create(timing);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        QSignalSpy started(policy.get(), &RestartPolicy::countdownStarted);
        connect(policy.get(), &RestartPolicy::act, this, [this] {
            QVERIFY(!controller->busy());
        });
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
        controller->installNow();
        makeOverdue();
        while (controller->busy()) {
            QVERIFY(!policy->countdownEnd().isValid());
            QCOMPARE(started.size(), 0);
            QTest::qWait(5);
        }
        QCOMPARE(controller->state(), UpdateController::RestartToFinish);
        // The restart gets its own time, although the updates were overdue.
        QVERIFY(policy->deadline() > QDateTime::currentDateTime());
        QCOMPARE(act.size(), 0);
    }

    void operationStopsTheCountdown()
    {
        options.insistence = UpdateOptions::Deadline;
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

    void deadlineWithSnoozes()
    {
        options.insistence = UpdateOptions::Deadline;
        options.deadlineDays = 2;
        options.snoozes = 1;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        QCOMPARE(policy->deadline(), memory->waitingSince().addMSecs(2 * 24 * 10));
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
        makeOverdue();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        QCOMPARE(policy->snoozesLeft(), 1);
        policy->snooze();
        QVERIFY(!policy->countdownEnd().isValid());
        QCOMPARE(policy->snoozesLeft(), 0);
        QVERIFY(policy->deadline() > QDateTime::currentDateTime());
        QTRY_VERIFY(policy->countdownEnd().isValid());
        policy->snooze(); // none left
        QVERIFY(policy->countdownEnd().isValid());
        QTRY_COMPARE(act.size(), 1);
    }

    void deadlineSurvivesNewLogins()
    {
        options.insistence = UpdateOptions::Deadline;
        wait();
        const QDateTime since = QDateTime::currentDateTime().addMSecs(-240);
        memory->setWaitingSince(since);
        create(timing);
        controller->start();
        QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::RestartToInstall);
        QCOMPARE(memory->waitingSince(), since);
    }

    void graceAfterLogin()
    {
        options.insistence = UpdateOptions::Deadline;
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
        options.insistence = UpdateOptions::Deadline;
        QSignalSpy remind(policy.get(), &RestartPolicy::remind);
        wait();
        backend->offline.staged = false; // another program's, which keeps the state while paused
        Q_EMIT backend->changedElsewhere();
        QTRY_VERIFY(!controller->busy());
        controller->pause(1);
        QCOMPARE(controller->state(), UpdateController::RestartToInstall);
        makeOverdue();
        memory->setLastReminder({});
        QTest::qWait(50);
        QCOMPARE(guard->asked, 0);
        QCOMPARE(remind.size(), 0);
    }

    void changingTheSettingStopsTheCountdown()
    {
        options.insistence = UpdateOptions::Deadline;
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        makeOverdue();
        QTRY_VERIFY(policy->countdownEnd().isValid());
        options.insistence = UpdateOptions::Remind;
        apply();
        QVERIFY(!policy->countdownEnd().isValid());
        QTest::qWait(120);
        QCOMPARE(act.size(), 0);
    }

    void manualDownloadsStayManual()
    {
        options.insistence = UpdateOptions::WhenAway;
        options.autoDownload = false;
        for (const auto mode : {UpdateOptions::OnRestart, UpdateOptions::RightAway}) {
            options.installMode = mode;
            create(timing);
            controller->start();
            QTRY_VERIFY(!controller->busy() && controller->state() == UpdateController::UpdatesAvailable);
            QVERIFY(!policy->mayAct());
            guard->setAway(true);
            QTest::qWait(30);
            QCOMPARE(guard->asked, 0);
            guard->setAway(false);
        }
    }

    void installsProgramsWhenAway()
    {
        options.insistence = UpdateOptions::WhenAway;
        options.installMode = UpdateOptions::RightAway;
        apply();
        backend->available[0].name = u"vim"_s;
        connect(policy.get(), &RestartPolicy::act, this, [this] {
            controller->installNow(true);
        });
        controller->start();
        QTRY_COMPARE(controller->state(), UpdateController::UpdatesAvailable);
        guard->setAway(true);
        QTRY_VERIFY(backend->calls.contains(u"install unattended"_s));
        QTRY_COMPARE(controller->state(), UpdateController::UpToDate);
        QTRY_VERIFY(!memory->waitingSince().isValid());
    }

    void cancelledRestartIsNotRepeatedAtOnce()
    {
        options.insistence = UpdateOptions::Deadline;
        auto times = timing;
        times.hour = 1000;
        create(times);
        QSignalSpy act(policy.get(), &RestartPolicy::act);
        wait();
        memory->setWaitingSince(QDateTime::currentDateTime().addDays(-8));
        QTRY_COMPARE(act.size(), 1); // and nothing comes of it
        QTest::qWait(300);
        QVERIFY(!policy->countdownEnd().isValid());
        QCOMPARE(act.size(), 1);
    }
};

QTEST_GUILESS_MAIN(PolicyTest)
#include "policytest.moc"
