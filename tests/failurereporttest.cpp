// SPDX-License-Identifier: GPL-2.0-or-later
#include "failurereport.h"
#include "systemlog.h"

#include <QTest>

using namespace Qt::StringLiterals;

class FailureReportTest : public QObject
{
    Q_OBJECT

    FailureContext context{.task = FailureContext::InstallDuringRestart,
                           .since = {},
                           .attempted = {{u"vim"_s, u"2:9.2-1"_s, u"x86_64"_s, u"updates"_s, u"Upgrade"_s},
                                         {u"kernel-core"_s, u"0:7.2-1"_s, u"x86_64"_s, u"updates"_s, u"Install"_s},
                                         {u"oldlib"_s, u"0:1.0-1"_s, u"noarch"_s, {}, u"Remove"_s}}};

private Q_SLOTS:
    void comparesVersions()
    {
        FailureFacts facts;
        QVERIFY(FailureReport::outcome(context.attempted, facts).missing.isEmpty()); // unknown is not missing
        QVERIFY(FailureReport::summary(context, facts).isEmpty());

        facts.installedKnown = true;
        facts.installed = {{u"vim.x86_64"_s, {u"2:9.1-1"_s}}, {u"kernel-core.x86_64"_s, {u"0:7.1-1"_s, u"0:7.2-1"_s}}, {u"oldlib.noarch"_s, {u"0:1.0-1"_s}}};
        const auto outcome = FailureReport::outcome(context.attempted, facts);
        QCOMPARE(outcome.done.size(), 1);
        QCOMPARE(outcome.done.first().name, u"kernel-core"_s);
        QCOMPARE(outcome.missing.size(), 2);
        QCOMPARE(FailureReport::summary(context, facts), u"Not installed: vim, oldlib. The other packages were installed."_s);

        const QString text = FailureReport::text(u"It broke"_s, context, facts);
        QVERIFY(text.contains(u"It broke"_s));
        QVERIFY(text.contains(u"vim.x86_64 2:9.2-1, still at 2:9.1-1"_s));
        QVERIFY(text.contains(u"kernel-core.x86_64 7.2-1"_s));
        QVERIFY(text.contains(u"oldlib.noarch 1.0-1, which should have been removed"_s));

        facts.installed = {{u"vim.x86_64"_s, {u"2:9.2-1"_s}}, {u"kernel-core.x86_64"_s, {u"0:7.2-1"_s}}};
        QVERIFY(FailureReport::outcome(context.attempted, facts).missing.isEmpty());
        QVERIFY(FailureReport::summary(context, facts).startsWith(u"All packages were installed"_s));
        facts.installed = {{u"oldlib.noarch"_s, {u"0:1.0-1"_s}}};
        QCOMPARE(FailureReport::summary(context, facts), u"Nothing was installed."_s);
    }

    void namesFailedScripts()
    {
        FailureFacts facts;
        facts.log = u"Dec 25 15:01:50 rpm[484]: install good-2.0-1.noarch: success\n"
                    "Dec 25 15:01:50 rpm[484]: scriptlet %prein(bad-2.0-1.noarch) failure: 2\n"
                    "Dec 25 15:01:50 rpm[484]: 1 elements failed, 1 scripts failed"_s;
        QCOMPARE(FailureReport::failedScripts(facts.log), QStringList{u"bad-2.0-1.noarch (%prein)"_s});
        QVERIFY(FailureReport::summary(context, facts).contains(u"bad-2.0-1.noarch (%prein)"_s));
        QVERIFY(FailureReport::text({}, context, facts).contains(u"Failed scripts of packages:\n  bad-2.0-1.noarch (%prein)"_s));
        QVERIFY(FailureReport::failedScripts({}).isEmpty());
    }

    void condensesLogs()
    {
        const QString log =
            u"2026 pk-offline-update[1]: percentage 12%\n"
            "2026 pk-offline-update[1]: package updating\tvim-9 (updates)\n"
            "2026 pk-offline-update[1]: status install\n"
            "2026 pk-offline-update[1]: sent msg to plymouth 'Installing Updates'\n"
            "2026 pk-offline-update[1]: writing actual results\n"_s;
        QCOMPARE(SystemLog::condense(log, 10), u"2026 pk-offline-update[1]: package updating\tvim-9 (updates)\n2026 pk-offline-update[1]: writing actual results"_s);
        QCOMPARE(SystemLog::condense(log, 1), u"…\n2026 pk-offline-update[1]: writing actual results"_s);
        QVERIFY(SystemLog::condense({}, 10).isEmpty());
    }
};

QTEST_GUILESS_MAIN(FailureReportTest)
#include "failurereporttest.moc"
