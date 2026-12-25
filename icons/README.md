<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# Icons

- `upsy.svg`: the logo, for System Settings and notifications.
- `upsy-symbolic.svg`: the same shape for the tray. The widget paints it in the text color of the Plasma theme, so
  its own color does not matter.
- `badges`: one SVG per state, drawn over the bottom right of the tray logo at 56% of its size. The widget leaves a
  small gap around it. Keep them round, without a margin, and readable at 12 pixels.

To use other badges, copy the directory, change the files and pass it to CMake as `UPDATER_BADGE_DIR`:

`up-to-date`, `updates-available`, `downloading`, `installing`, `restart-needed`, `apps-need-restart`, `paused`, `error`
