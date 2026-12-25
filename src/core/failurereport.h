// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatebackend.h"

#include <QCoreApplication>

/// Puts everything that is known about a failure into words.
class FailureReport
{
    Q_DECLARE_TR_FUNCTIONS(FailureReport)
public:
    struct Outcome {
        QList<PendingUpdate> done;
        QList<PendingUpdate> missing;
    };
    /// Which of the updates are in place now.
    static Outcome outcome(const QList<PendingUpdate> &attempted, const FailureFacts &facts);

    /// "badpkg-2.0-1.noarch (%prein)" for each script that failed. RPM only logs them if its syslog plugin is installed.
    static QStringList failedScripts(const QString &log);

    /// A few sentences that say how far it got; may be empty.
    static QString summary(const FailureContext &context, const FailureFacts &facts);

    /// Everything, as plain text to read, copy and send to somebody who can help.
    static QString text(const QString &message, const FailureContext &context, const FailureFacts &facts);
};
