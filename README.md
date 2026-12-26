<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# Upsy

Downloads updates in the background and installs them when you choose. It shows its state in the Plasma system
tray, with a popup like Audio Volume or Networks. It works through PackageKit, is made for Fedora, and
is not part of the Fedora Project. Early prototype.

It has two parts:

- `upsy`, a small background program that does the updating. It knows nothing about Plasma's widgets.
- A Plasma widget and a System Settings page. Other desktops could add their own.

## Made with AI, contributions welcome

This tool was made entirely with AI. The maintainer had the idea, makes the decisions and tests the result, but
does not know C++, CMake or systemd and cannot vouch for the code. If you do know them, your help is very
welcome, whether it is a review, a bug report or a patch.

An experienced look would help most with:

- `src/core/packagekitbackend.cpp`: the calls to PackageKit, which really change the system, and sharing its
  offline updates with Discover.
- `src/daemon/sessionrestarter.cpp`: ending the session, and the experimental single restart with systemd's soft
  reboot.
- `src/core/restartpolicy.cpp` and `src/daemon/systemguard.cpp`: restarting without being asked, if the user chose that.
- `src/core/systemabilities.cpp`: which package managers can do what.
- `src/core/releasefinder.cpp`: finding new versions of a distribution, on others than Fedora too.
- `src/core/restartpackages.cpp`: the packages that should wait for a restart.
- `src/core/updatecontroller.cpp`: what happens after errors, interrupted updates and unexpected restarts.
- `deploy/rpm/upsy.spec`: Fedora packaging.

| Tested | How |
| --- | --- |
| Decisions in the update logic, reminders, countdowns | Automatic tests with a pretend package manager |
| Checking, downloading, scheduling, cancelling and installing, also security updates alone; restart flags | Real PackageKit 1.4.1 with its DNF5 backend, on Ubuntu, with made-up packages |
| Another program or dnf installing, scheduling or cancelling updates meanwhile | The same, with a script in the place of Discover |
| Popup, tray icon, notifications and settings page | Plasma 6.7 on Ubuntu, on a virtual X11 screen |
| Reasons against an automatic restart, such as a video or another user | Pretend system services |
| Turning the computer off with updates waiting | The virtual machine: installed when it was turned on again |
| Upgrading Upsy with dnf while it runs | Ubuntu, with the packages from `deploy/rpm/upsy.spec` |
| Installing during a restart, before turning off, and with a single restart, also Plymouth's progress screen | Virtual machine with the same PackageKit, driven by a script instead of the popup |
| Details after a failure: failing scripts, file conflicts, damaged and missing packages | Real PackageKit with packages that fail on purpose; one of them also during a restart in the virtual machine |
| Finding a new version of the system | Automatic tests with made-up lists, and the AppStream file in the virtual machine. Fedora's web address only by reading what it answers |
| Upgrading to a new version of the system | The virtual machine, between two made-up versions of three packages: one upgrade that works, one with a failing package |
| Hiding what a system cannot do | Automatic tests, the settings page without PackageKit's service for restarts, and a build without the single restart. No other package manager than DNF5 was tried |

Not tested yet: a real upgrade from one Fedora version to the next, so try it in a virtual machine first;
automatic restarts, the password prompt, real hardware, and running next to Discover's automatic updates. Treat it as a prototype, and
keep backups.

## Try it without touching your system

    sudo dnf install gcc-c++ cmake gettext ninja-build extra-cmake-modules \
        "cmake(Qt6Core)" "cmake(Qt6Qml)" "cmake(Qt6Svg)" \
        "cmake(KF6Config)" "cmake(KF6CoreAddons)" "cmake(KF6I18n)" "cmake(KF6IdleTime)" \
        "cmake(KF6KCMUtils)" "cmake(KF6Kirigami)" "cmake(KF6Notifications)" "cmake(Plasma)" \
        "cmake(packagekitqt6)" "cmake(AppStreamQt)" "pkgconfig(systemd)"

    cmake -B build -G Ninja
    cmake --build build
    ./build/bin/upsy --demo &
    QT_PLUGIN_PATH=$PWD/build/bin plasmawindowed org.upsy

`--demo` pretends to update. Without installing anything the popup can only be shown in a window of its own. To
see it in the tray, install the packages below and run `upsy --demo`.

While a demo runs, the widget follows it instead of the real program. Right-click the tray icon to choose what
the demo pretends, such as each way to handle waiting updates. An hour lasts a second there. Press Ctrl+C to end it.

## Install it

`deploy/rpm/upsy.spec` builds two packages from `upsy-<version>.tar.gz`: `upsy` and
`upsy-plasma`. Install both. Then restart Plasma's panel, which only looks for new
widgets when it starts, and start the program, which otherwise starts at your next login:

    systemctl --user restart plasma-plasmashell.service
    upsy &

The program checks for updates and downloads them. By default, the next restart then installs them, whether you
start it in the popup or in Plasma's menu. If the computer is turned off instead, they are installed the next time it
is turned on. **Not This Time** in the popup lets the next restart pass without installing anything.
If the settings page warns about Discover, turn off its automatic
updates first.

After an upgrade of these packages, the program starts over as the new version within a minute or so. The popup
and the settings page follow at the next login.

If an update fails, the popup says what is known about the reason, and **Show Details** shows a report to read or copy:
the error message, which packages were installed and which were not, and the system log from that time. The last
report about an install stays in the menu of the tray icon until an install works. PackageKit does not pass on
everything, so the report also has a command to try again in a terminal. RPM only logs which script of a package
failed if `rpm-plugin-syslog` is installed, which the package recommends. The log can only be read by administrators.

PackageKit lets whoever sits at the computer install updates without a password, but not remote users.

## New versions of the system

When a new version of the distribution is out, a line at the bottom of the popup says so, after one notification. Upsy never upgrades to
it by itself, whatever the settings are. **Upgrade…** first explains what happens and lists the enabled repositories, because
one that is not ready for the new version can stop the upgrade. Then:

1. Ordinary updates come first. If there are any, Upsy offers those instead.
2. The new version is downloaded, which needs an administrator's password. The popup then lists the changes, with the packages that will be removed on top.
3. Nothing else happens until **Restart and Upgrade…**. An ordinary restart does not install it. Until then, or until
   **Cancel Upgrade**, there are no other updates, because PackageKit only thinks of the new version.

If it fails, the report has the commands to try the same in a terminal. The checks for new versions can be turned off on the Advanced page.

## Settings

| Setting | Choices, default first |
| --- | --- |
| Install updates | During a restart; Smart; while the computer is running |
| When updates wait for me | Remind me; only the tray icon; also restart while I am away; also restart after some days |
| Check for updates | Daily, weekly, monthly, custom |
| Download without asking | On, off |
| Advanced | More packages for Smart, daily security checks, news about new versions of the system, when you count as away, hours without automatic restarts, how often a deadline can be put off, one restart instead of two |

**During a restart** schedules the updates as soon as they are downloaded. A restart from Plasma's menu always takes
two restarts; the single restart works only from the popup. While updates are paused, a restart installs nothing.

**Smart** installs into the running system, unless a system package such as the kernel, a graphics driver or Plasma
is part of the updates, or something is unclear. Then all of them wait for a restart. It goes by the restart flags
of the distribution's advisories, by its own list of packages, because the flags are sometimes missing, and by the
lists in `/etc/dnf/suggest-reboot.d`.

After an install into the running system, the popup says what is left to do: restart, log out, or close and reopen
certain programs. Fedora's advisories do not flag programs, so Upsy looks for open programs that still use replaced files.

**Automatic restarts** happen only if you choose them. There is always a countdown: two minutes if you are away,
which any input stops, and 15 minutes after a deadline, which you can put off. They wait while packages are being
installed, a video or call is running, somebody else is logged in, another program blocks shutdowns, or the computer
runs on battery. Programs can still ask about unsaved work, but do not rely on it.

The settings are a System Settings page. The **Configure** button in the popup opens it. The program follows
changes as soon as you apply them, in `--demo` too, which uses the same settings as the real thing.

Upsy and Discover share PackageKit's offline updates. If Discover schedules or cancels some, Upsy shows that. Installing
something with dnf makes PackageKit drop what is prepared and scheduled, and opening Discover can drop what is
prepared. Upsy then prepares the updates again, and schedules them again if they are meant for the next restart. If Discover is set to update automatically,
it schedules updates without asking you in Upsy, so the page warns about that. It also tells you when Discover will notify you
about updates. The page only reads Discover's settings. Its button opens Discover's page, where you can choose
**Manually** and set the notification frequency to **Never**.

## Other distributions

Upsy asks PackageKit which package manager it uses and what that can do, and hides the rest. PackageKit does not
say whether a package manager knows which updates need a restart, so `src/core/systemabilities.cpp` has a list,
made by reading PackageKit's source. Without that knowledge there is no Smart mode. Upsy refuses to work with package managers
that are not on the list, because some ignore the request to only download.

New versions of the system come from the distribution's own AppStream file, `/usr/share/metainfo/<id>.metainfo.xml` with the type
`operating-system`. A new stable release in there is offered once its date has come, always the next one after the
running version. If a distribution updates that file late, `UPDATER_RELEASES_URL` can name a web address to ask once a day as well. It
answers with such an AppStream file, or with JSON like
[Fedora's](https://admin.fedoraproject.org/pkgdb/api/collections/), which the spec file sets. The request says nothing about the computer but
"Upsy". Distributions with neither, and rolling ones, just never show anything.

Upgrading works where PackageKit's package manager can do it during a restart: DNF5, and Zypper, which was not tried. Elsewhere the
popup only shows the news and a link to the distribution's website.

The single restart needs systemd 254 (2023) or newer. The build leaves it out if systemd is older or not found, and
the program checks again while running. After such a restart Plymouth would not show its screen, because systemd
thinks that it still runs. The package adds a small file for `plymouth-start.service` that solves this. It
belongs in Plymouth, and can go once it is there.

## Translations

The texts are ready to be translated, but there are no translations yet. See `po/README.md`.

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `BUILD_PLASMA` | `ON` | Build the Plasma widget and the System Settings page |
| `UPDATER_SINGLE_RESTART` | `auto` | Offer one restart instead of two: `ON`, `OFF`, or `auto` to look for systemd 254 or newer |
| `UPDATER_RELEASES_URL` | empty | Web address with the versions of the distribution, besides its AppStream file |
| `UPDATER_NAME` | `Upsy` | Name of the program shown to the user |
| `UPDATER_LOGO` | `icons/upsy.svg` | Logo in System Settings and notifications: an installed icon's name, or an SVG file to install |
| `UPDATER_TRAY_LOGO` | `icons/upsy-symbolic.svg` | Logo in the tray: an installed icon's name, or an SVG/PNG file to embed. If the name ends in `-symbolic`, it is painted in the theme's text color, otherwise it keeps its colors |
| `UPDATER_BADGE_DIR` | `icons/badges` | Directory with one badge SVG per state |
| `UPDATER_ICON_<STATE>` | empty | A complete icon for one state, instead of logo and badge |

The states are `UP_TO_DATE`, `UPDATES_AVAILABLE`, `DOWNLOADING`, `INSTALLING`, `RESTART_NEEDED`,
`APPS_NEED_RESTART`, `PAUSED` and `ERROR`. For example:

    cmake -B build -DUPDATER_LOGO=branding/mydistro.svg -DUPDATER_TRAY_LOGO=branding/mydistro-symbolic.svg

The distribution's name in messages such as "Fedora Linux is up to date" comes from `/etc/os-release`.

## Code

- `src/core`: the update logic. Needs only QtCore, QtDBus, QtNetwork, AppStreamQt and PackageKit-Qt. `UpdateBackend` is one package
  manager, `PackageKitBackend` talks to PackageKit, `FakeBackend` pretends, and `UpdateController` decides what happens when.
- `src/settings`: the user's choices, `~/.config/upsyrc`, as a KConfig schema shared by the program and
  the settings page.
- `src/daemon`: the background program. `UpdateService` is what widgets see on the session bus: the object
  `/Updates` of `org.upsy.daemon`, with the interface `org.upsy.Updates`.
- `src/applet`: the Plasma widget.
- `src/kcm`: the System Settings page.
- `tests/controllertest`, `tests/policytest`, `tests/outdatedprogramstest`, `tests/descriptiontexttest`, `tests/failurereporttest`,
  `tests/systemabilitiestest`, `tests/releasefindertest`, `tests/coretranslatortest`: run with `ctest --test-dir build`.
- `tests/packagekitlivecheck`: runs one real operation. `install` really installs updates, so use it in a throwaway
  virtual machine.

## License

GPL-2.0-or-later. The text is in `LICENSES/GPL-2.0-or-later.txt`.
