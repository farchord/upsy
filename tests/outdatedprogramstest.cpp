// SPDX-License-Identifier: GPL-2.0-or-later
#include "outdatedprograms.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

class OutdatedProgramsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void find()
    {
        const QByteArray user = "0::/user.slice/user-1000.slice/user@1000.service/";
        const QByteArray old = "7f00-7f10 r-xp 00000000 00:1f 42    /usr/lib64/libfoo.so.1;676a (deleted)\n";
        const QByteArray current = "7f00-7f10 r-xp 00000000 00:1f 42    /usr/lib64/libfoo.so.1\n";
        const QByteArray harmless =
            "7f00-7f10 rw-s 00000000 00:01 42    /memfd:shared (deleted)\n"
            "7f00-7f10 r--p 00000000 00:1f 42    /usr/share/icons/icon-theme.cache (deleted)\n"
            "7f00-7f10 r-xp 00000000 00:1f 42    /home/me/build/thing (deleted)\n";

        QTemporaryDir proc;
        int number = 100;
        auto add = [&](const QByteArray &cgroup, const QByteArray &maps) {
            const QDir directory(proc.filePath(QString::number(++number)));
            QVERIFY(directory.mkpath(u"."_s));
            QFile first(directory.filePath(u"cgroup"_s));
            QVERIFY(first.open(QIODevice::WriteOnly) && first.write(cgroup + '\n') > 0);
            QFile second(directory.filePath(u"maps"_s));
            QVERIFY(second.open(QIODevice::WriteOnly) && second.write(maps) > 0);
        };
        add(user + "app.slice/app-org.kde.dolphin-1234.scope", current + old);
        add(user + "app.slice/app-org.kde.dolphin-5678.scope", old);
        add(user + "app.slice/app-org.kde.konsole@1a2b3c.service/tab(77).scope", old);
        add(user + "app.slice/app-gnome-org.gnome.Maps-99.scope", old);
        add(user + "app.slice/app-my\\x2deditor@0.service", old);
        add(user + "app.slice/app-org.kde.kate-4321.scope", current + harmless);
        add(user + "app.slice/app-org.kde.kdeconnect.daemon@autostart.service", old);
        add(user + "session.slice/plasma-plasmashell.service", old);
        add("0::/system.slice/cups.service", old);

        QCOMPARE(OutdatedPrograms::find(proc.path()), QStringList({u"my-editor"_s, u"org.gnome.Maps"_s, u"org.kde.dolphin"_s, u"org.kde.konsole"_s}));
        QCOMPARE(OutdatedPrograms::find(u"/nowhere"_s), QStringList());
    }
};

QTEST_GUILESS_MAIN(OutdatedProgramsTest)
#include "outdatedprogramstest.moc"
