// SPDX-License-Identifier: GPL-2.0-or-later
#include "descriptiontext.h"

#include <QRegularExpression>
#include <QStringList>

using namespace Qt::StringLiterals;

QString DescriptionText::reflow(const QString &text)
{
    static const QRegularExpression listEntry(u"^([-*+•o]|\\d+[.)])\\s"_s);

    QString result;
    bool join = false;
    const QStringList lines = text.trimmed().split(u'\n');
    for (const QString &line : lines) {
        const QString words = line.simplified();
        if (words.isEmpty()) {
            if (join) {
                result += "\n\n"_L1;
            }
            join = false;
            continue;
        }
        if (join) {
            result += listEntry.match(words).hasMatch() ? u'\n' : u' ';
        }
        result += words;
        join = true;
    }
    return result;
}
