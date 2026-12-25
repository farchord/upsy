// SPDX-License-Identifier: GPL-2.0-or-later
#include "descriptiontext.h"

#include <QTest>

using namespace Qt::StringLiterals;

class DescriptionTextTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void reflow_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");
        QTest::newRow("empty") << u""_s << u""_s;
        QTest::newRow("only space") << u" \n\n "_s << u""_s;
        QTest::newRow("wrapped") << u"An editor that is\nsmall and fast.\n"_s << u"An editor that is small and fast."_s;
        QTest::newRow("paragraphs") << u"First\npart.\n\n\nSecond."_s << u"First part.\n\nSecond."_s;
        QTest::newRow("list") << u"Features:\n - one that is\n   long\n * two\n1. three"_s << u"Features:\n- one that is long\n* two\n1. three"_s;
        QTest::newRow("no list") << u"Runs at -5\n-5 is cold, or\n2.5 of them"_s << u"Runs at -5 -5 is cold, or 2.5 of them"_s;
    }

    void reflow()
    {
        QFETCH(QString, text);
        QFETCH(QString, expected);
        QCOMPARE(DescriptionText::reflow(text), expected);
    }
};

QTEST_GUILESS_MAIN(DescriptionTextTest)
#include "descriptiontexttest.moc"
