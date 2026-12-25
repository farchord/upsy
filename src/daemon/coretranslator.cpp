// SPDX-License-Identifier: GPL-2.0-or-later
#include "coretranslator.h"

#include <KLocalizedString>

#include <QByteArrayView>
#include <QString>

bool CoreTranslator::isEmpty() const
{
    return false;
}

QString CoreTranslator::translate(const char *context, const char *sourceText, const char *, int) const
{
    const QByteArrayView name(context);
    if (name != "UpdateController" && name != "PackageKitBackend" && name != "FailureReport") {
        return {}; // Qt's own texts have their own translations
    }
    // The core fills in %1 itself, with QString::arg(). KLocalizedString would
    // complain about a missing value, so it gets "%1" as the value of %1.
    KLocalizedString text = ki18n(sourceText);
    const QString source = QString::fromUtf8(sourceText);
    for (int i = 1; i <= 9 && source.contains(u'%' + QString::number(i)); ++i) {
        text = text.subs(QString(u'%' + QString::number(i)));
    }
    return text.toString();
}
