// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

/// The user's choices, as far as the update logic needs them.
struct UpdateOptions {
    enum Mode {
        Passive, ///< only tells; every step is the user's
        Automatic, ///< downloads by itself, and any restart installs
        Forceful, ///< also restarts by itself, after a countdown
    };
    enum Frequency { EachRestart, Daily, Weekly, Monthly };
    /// When the Forceful mode restarts.
    enum Condition {
        WhenLocked, ///< the session has been locked for lockedMinutes
        WhenReady, ///< the updates have been ready for readyMinutes
    };

    bool enabled = true; ///< without this, nothing is checked, downloaded or installed
    Mode mode = Automatic;
    Frequency checkFrequency = Weekly;

    Condition condition = WhenLocked;
    int lockedMinutes = 30;
    int readyMinutes = 4 * 60;
};
