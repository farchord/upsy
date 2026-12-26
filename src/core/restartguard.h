// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QDateTime>
#include <QObject>

/// Knows whether the computer may be restarted without asking anyone.
class RestartGuard : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    /// When the session was locked; invalid if it is not.
    virtual QDateTime lockedSince() const = 0;
    /// Finds out if something else needs the computer. Answers with answered().
    virtual void ask() = 0;

Q_SIGNALS:
    void lockedChanged();
    /// `reason` is empty if nothing speaks against a restart. Whoever cannot
    /// tell must give a reason.
    void answered(const QString &reason);
};
