// SPDX-License-Identifier: GPL-2.0-or-later
#include "systemabilities.h"

#include <QTest>

using namespace Qt::StringLiterals;

class SystemAbilitiesTest : public QObject
{
    Q_OBJECT

    // What PackageKit 1.4.1 answers with its dnf5 backend.
    static constexpr qulonglong Dnf5Roles = 16960712702;

private Q_SLOTS:
    void versions()
    {
        QCOMPARE(SystemAbilities::majorVersion(u"261.3-1.fc45"_s), 261);
        QCOMPARE(SystemAbilities::majorVersion(u"v254~rc1"_s), 254);
        QCOMPARE(SystemAbilities::majorVersion(u"252"_s), 252);
        QCOMPARE(SystemAbilities::majorVersion({}), 0);
    }

    void fedora()
    {
        const auto abilities = SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, false, u"261.3-1.fc45"_s);
        QCOMPARE(abilities.problem, SystemAbilities::None);
        QVERIFY(abilities.smart());
        QVERIFY(abilities.refresh && abilities.updateDetails && abilities.descriptions && abilities.installedVersions && abilities.installDuringRestart);
#ifdef UPDATER_SINGLE_RESTART
        QVERIFY(abilities.singleRestart);
#else
        QVERIFY(!abilities.singleRestart);
#endif
        QVERIFY(!SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, false, u"253.1"_s).singleRestart);
        QVERIFY(!SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, false, {}).singleRestart);
    }

    void limitedSystems()
    {
        UpdateOptions smart;
        smart.installMode = UpdateOptions::Smart;

        const auto arch = SystemAbilities::judge(u"alpm"_s, Dnf5Roles, true, false, u"261"_s);
        QCOMPARE(arch.problem, SystemAbilities::None);
        QVERIFY(!arch.smart());
        QCOMPARE(arch.limited(smart).installMode, UpdateOptions::OnRestart);

        const auto withoutOffline = SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, false, false, u"261"_s);
        QVERIFY(!withoutOffline.smart() && !withoutOffline.singleRestart);
        QCOMPARE(withoutOffline.limited(smart).installMode, UpdateOptions::RightAway);
        QCOMPARE(withoutOffline.limited({}).installMode, UpdateOptions::RightAway);

        const auto withoutDetails = SystemAbilities::judge(u"dnf5"_s, Dnf5Roles & ~(1ULL << 8), true, false, u"261"_s);
        QVERIFY(!withoutDetails.updateDetails && !withoutDetails.smart());
    }

    void systemUpgrades()
    {
        QVERIFY(SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, false, {}).systemUpgrade);
        QVERIFY(!SystemAbilities::judge(u"dnf5"_s, Dnf5Roles & ~(1ULL << 33), true, false, {}).systemUpgrade);
        QVERIFY(!SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, false, false, {}).systemUpgrade);
        QVERIFY(!SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, true, {}).systemUpgrade);
        QVERIFY(!SystemAbilities::judge(u"apt"_s, Dnf5Roles, true, false, {}).systemUpgrade);
        QVERIFY(SystemAbilities::judge(u"zypp"_s, Dnf5Roles, true, false, {}).upgradeNeedsSimulation);
    }

    void unusableSystems()
    {
        QCOMPARE(SystemAbilities::judge(u"nix"_s, Dnf5Roles, true, false, u"261"_s).problem, SystemAbilities::UnknownBackend);
        QCOMPARE(SystemAbilities::judge(u"dnf5"_s, Dnf5Roles, true, true, u"261"_s).problem, SystemAbilities::ImageBased);
        QCOMPARE(SystemAbilities::judge(u"dnf5"_s, Dnf5Roles & ~(1ULL << 22), true, false, u"261"_s).problem, SystemAbilities::NoUpdates);
    }
};

QTEST_GUILESS_MAIN(SystemAbilitiesTest)
#include "systemabilitiestest.moc"
