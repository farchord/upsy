// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "restartguard.h"

/**
 * Asks KDE, systemd and the package database whether a restart would disturb.
 * Reasons against it: a video, call or presentation, somebody else logged in,
 * running on battery, a program that blocks shutdowns, or packages being changed.
 */
class SystemGuard : public RestartGuard
{
    Q_OBJECT
public:
    /// The demo only watches whether the session is locked.
    explicit SystemGuard(bool demo, QObject *parent = nullptr);

    /// Whether any program is installing or removing packages right now.
    static bool packagesAreChanging();

    QDateTime lockedSince() const override;
    void ask() override;

private Q_SLOTS:
    void setLocked(bool locked);

private:
    void done(const QString &reason);

    const bool m_demo;
    QDateTime m_lockedSince;
    int m_pending = 0;
    QString m_reason;
};
