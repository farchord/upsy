// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QStringList>

/// The user's choices, as far as the update logic needs them.
struct UpdateOptions {
    enum InstallMode {
        OnRestart, ///< offline update: nothing changes while programs run
        Smart, ///< like RightAway, unless the batch contains something that needs a restart
        RightAway, ///< into the running system
    };
    /// What to do about updates that wait for the user.
    enum Insistence {
        Quiet, ///< only the tray icon
        Remind, ///< notifications, more often as time passes
        WhenAway, ///< also finishes the job while nobody uses the computer
        Deadline, ///< also finishes the job after some days, with a countdown
    };

    InstallMode installMode = OnRestart;
    /// Names of packages that make Smart wait for a restart, besides the built-in ones. May contain * and ?.
    QStringList restartPackages;

    int checkIntervalHours = 24;
    bool dailySecurityChecks = true; ///< matters only when checkIntervalHours is more than a day
    bool autoDownload = true;

    Insistence insistence = Remind;
    int awayMinutes = 30; ///< used by RestartGuard, not by the logic itself
    /// WhenAway never acts between these hours of the day. Equal means no such hours.
    int activeFromHour = 8;
    int activeToHour = 22;
    int deadlineDays = 7;
    int snoozes = 3; ///< how often a Deadline countdown can be put off
};
