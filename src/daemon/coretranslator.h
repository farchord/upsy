// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QTranslator>

/// Lets the update logic, which only knows Qt, use the same .mo file as the rest of the program.
class CoreTranslator : public QTranslator
{
    Q_OBJECT
public:
    using QTranslator::QTranslator;

    bool isEmpty() const override;
    QString translate(const char *context, const char *sourceText, const char *disambiguation, int n) const override;
};
