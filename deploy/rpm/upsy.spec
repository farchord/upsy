%global app_id org.upsy
# No translations yet, so their file lists may be empty.
%global _empty_manifest_terminate_build 0

Name:           upsy
Version:        0.10.1
Release:        1%{?dist}
Summary:        Downloads updates in the background and installs them when you choose

License:        GPL-2.0-or-later
URL:            https://github.com/farchord/upsy
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  desktop-file-utils
BuildRequires:  extra-cmake-modules
BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  kf6-rpm-macros
BuildRequires:  systemd-rpm-macros
BuildRequires:  cmake(AppStreamQt)
BuildRequires:  pkgconfig(appstream)
BuildRequires:  cmake(KF6Config)
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6Notifications)
BuildRequires:  cmake(packagekitqt6)
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Test)
# Its version decides whether the single restart is offered
BuildRequires:  pkgconfig(systemd)
# Only for the plasma subpackage
BuildRequires:  cmake(KF6KCMUtils)
BuildRequires:  cmake(KF6Kirigami)
BuildRequires:  cmake(Plasma)
BuildRequires:  cmake(Qt6Qml)
BuildRequires:  cmake(Qt6Svg)

# Finds, downloads and installs the updates.
Requires:       PackageKit
Requires:       hicolor-icon-theme
# Logs which script of a package failed. PackageKit does not say.
Recommends:     rpm-plugin-syslog
# Lists the versions of Fedora, with a web page for each.
Recommends:     fedora-appstream-metadata
# This package has no user interface of its own.
Recommends:     (%{name}-plasma if plasma-workspace)

%description
Upsy finds and downloads system updates in the background through
PackageKit, and installs them at the next restart or right away,
whichever you choose. This package holds the background program. The user
interface is in a separate package for each desktop.

%package plasma
Summary:        Plasma widget and settings page for %{name}
Requires:       %{name}%{?_isa} = %{version}-%{release}
Requires:       plasma-workspace
# Opens the settings page.
Requires:       plasma-systemsettings
# QML modules, which RPM does not find by itself.
Requires:       qt6qml(QtQuick)
Requires:       qt6qml(QtQuick.Controls)
Requires:       qt6qml(QtQuick.Layouts)
Requires:       qt6qml(org.kde.kcmutils)
Requires:       qt6qml(org.kde.kirigami)
Requires:       qt6qml(org.kde.plasma.components)
Requires:       qt6qml(org.kde.plasma.core)
Requires:       qt6qml(org.kde.plasma.extras)
Requires:       qt6qml(org.kde.plasma.plasmoid)

%description plasma
Shows the state of system updates in the Plasma system tray, and adds a page
to System Settings.

%prep
%autosetup

%build
# Fedora's AppStream file can be weeks late with a new version. This list is not.
%cmake_kf6 -DBUILD_TESTING=ON \
    -DUPDATER_RELEASES_URL=https://admin.fedoraproject.org/pkgdb/api/collections/
%cmake_build

%install
%cmake_install
# These fail as long as there are no translations.
%find_lang %{name} || touch %{name}.lang
%find_lang plasma_applet_%{app_id} || touch plasma_applet_%{app_id}.lang
%find_lang kcm_upsy || touch kcm_upsy.lang

%check
desktop-file-validate %{buildroot}%{_kf6_datadir}/applications/*.desktop
desktop-file-validate %{buildroot}%{_sysconfdir}/xdg/autostart/%{app_id}.desktop
%ctest

%files -f %{name}.lang
%license LICENSES/GPL-2.0-or-later.txt
%doc README.md
%{_kf6_bindir}/%{name}
%{_kf6_datadir}/applications/%{app_id}.desktop
%{_kf6_datadir}/dbus-1/services/%{app_id}.daemon.service
%{_kf6_datadir}/icons/hicolor/scalable/apps/%{name}.svg
%{_kf6_datadir}/knotifications6/%{name}.notifyrc
%config(noreplace) %{_sysconfdir}/xdg/autostart/%{app_id}.desktop
# Shows the progress screen during the single restart. Plymouth may not be installed.
%dir %{_unitdir}/plymouth-start.service.d
%{_unitdir}/plymouth-start.service.d/50-upsy.conf

%files plasma -f plasma_applet_%{app_id}.lang -f kcm_upsy.lang
%{_kf6_datadir}/applications/kcm_upsy.desktop
%{_kf6_qtplugindir}/plasma/applets/%{app_id}.so
%{_kf6_qtplugindir}/plasma/kcms/systemsettings/kcm_upsy.so

%changelog
* Wed Dec 30 2026 Steve Cossette <farchord@gmail.com> - 0.10.1-1
- Let early updates wait also if no check has run since version 0.10.0
- Tell about waiting updates once per check, not at each login and every day

* Mon Dec 28 2026 Steve Cossette <farchord@gmail.com> - 0.10.0-1
- Updates that come out before the next check is due no longer download or
  notify early; the popup lists them, says when they are due, and has a button
  to download them now
- Say in the journal why Upsy looks for updates

* Sat Dec 26 2026 Steve Cossette <farchord@gmail.com> - 0.9.1-1
- Try again when another program, such as Discover, interrupts a check
- Say so when the list of updates is from an earlier check

* Sat Dec 26 2026 Steve Cossette <farchord@gmail.com> - 0.9.0-1
- Simplify the settings: on or off, and a Passive, Automatic or Forceful mode
- Always install updates during a restart, with one reboot or two
- Say how many updates are security fixes

* Sat Dec 26 2026 Steve Cossette <farchord@gmail.com> - 0.8.0-1
- Tell about new versions of the system, and upgrade to them when asked

* Fri Dec 25 2026 Steve Cossette <farchord@gmail.com> - 0.7.0-1
- Show the details when an update fails
- Hide what the package manager or systemd cannot do
- Show Plymouth's progress screen during the single restart

* Fri Dec 25 2026 Steve Cossette <farchord@gmail.com> - 0.6.1-1
- Show package descriptions in the popup
- Install downloaded updates at any restart, unless told otherwise
- Prepare for translations

* Thu Dec 24 2026 Steve Cossette <farchord@gmail.com> - 0.6.0-1
- Use PackageKit instead of the DNF5 service

* Thu Dec 24 2026 Steve Cossette <farchord@gmail.com> - 0.5.0-1
- First package
