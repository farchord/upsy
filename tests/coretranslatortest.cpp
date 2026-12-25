// SPDX-License-Identifier: GPL-2.0-or-later
#include "coretranslator.h"

#include <QTest>

using namespace Qt::StringLiterals;

class CoreTranslatorTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void keepsPlaceholders()
    {
        const CoreTranslator translator;
        QCOMPARE(translator.translate("FailureReport", "Plain text", nullptr, -1), u"Plain text"_s);
        QCOMPARE(translator.translate("FailureReport", "%1, still at %2", nullptr, -1), u"%1, still at %2"_s);
        QCOMPARE(translator.translate("FailureReport", "%1, still at %2", nullptr, -1).arg(u"a"_s, u"b"_s), u"a, still at b"_s);
        QVERIFY(translator.translate("QPlatformTheme", "OK", nullptr, -1).isNull());
    }
};

QTEST_GUILESS_MAIN(CoreTranslatorTest)
#include "coretranslatortest.moc"
