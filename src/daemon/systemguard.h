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
    /// The demo only watches whether the user is away.
    explicit SystemGuard(bool demo, QObject *parent = nullptr);

    void setAwayAfter(int milliseconds);

    /// Whether any program is installing or removing packages right now.
    static bool packagesAreChanging();

    bool away() const override;
    void ask() override;

private:
    void done(const QString &reason);

    const bool m_demo;
    int m_awayAfter = 0;
    int m_timeout = 0;
    bool m_away = false;
    int m_pending = 0;
    QString m_reason;
};
