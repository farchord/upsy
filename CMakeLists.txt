# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(upsy VERSION 0.10.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Branding. Distributions can change these without touching the code, e.g.
#   cmake -B build -DUPDATER_TRAY_LOGO=distributor-logo-symbolic
# ---------------------------------------------------------------------------
set(UPDATER_NAME "Upsy" CACHE STRING
    "Name of the program shown to the user")
set(UPDATER_LOGO "icons/upsy.svg" CACHE STRING
    "Logo in System Settings and notifications: the name of an installed icon, or an SVG file to install")
set(UPDATER_TRAY_LOGO "icons/upsy-symbolic.svg" CACHE STRING
    "Logo under the badges in the tray: the name of an installed icon, or an SVG/PNG file to embed. If the name ends in -symbolic, it is painted in the theme's text color")
set(UPDATER_BADGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/icons/badges" CACHE PATH
    "Directory with the badge SVGs drawn over the tray logo (one per state, see icons/README.md)")

# To replace the finished icon of one state, set UPDATER_ICON_<STATE> to an
# icon name or an SVG/PNG path. No logo or badge is drawn for that state.
set(UPDATER_STATES
    up-to-date updates-available downloading
    restart-needed paused error)
foreach(state IN LISTS UPDATER_STATES)
    string(TOUPPER "${state}" var)
    string(REPLACE "-" "_" var "${var}")
    set(UPDATER_ICON_${var} "" CACHE STRING
        "Complete icon for the '${state}' state (name or file); empty = logo + badge")
endforeach()

set(UPDATER_SINGLE_RESTART "auto" CACHE STRING
    "Offer to install updates with one restart instead of two (experimental): ON, OFF, or auto to look for systemd 254 or newer")

set(UPDATER_RELEASES_URL "" CACHE STRING
    "Web address with the versions of the distribution, for when its AppStream file is late: an AppStream file, or JSON as Fedora has it; empty = only the file")

option(BUILD_TESTING "Build the tests" ON)
option(BUILD_PLASMA "Build the Plasma widget and the System Settings page" ON)

# UPDATER_LOGO_NAME is what the desktop files and metadata refer to.
get_filename_component(logo_file "${UPDATER_LOGO}" ABSOLUTE)
if(EXISTS "${logo_file}" AND logo_file MATCHES "\\.svg$")
    set(UPDATER_LOGO_NAME "upsy")
elseif(UPDATER_LOGO MATCHES "[/.](svg|svgz|png)$|/")
    message(FATAL_ERROR "UPDATER_LOGO must be an icon name or an existing SVG file: ${UPDATER_LOGO}")
else()
    set(UPDATER_LOGO_NAME "${UPDATER_LOGO}")
    set(logo_file "")
endif()

find_package(ECM 6.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core DBus Gui Network)
find_package(KF6 6.0 REQUIRED COMPONENTS Config CoreAddons I18n Notifications)
find_package(packagekitqt6 1.1.3 REQUIRED)
find_package(AppStreamQt 1.0 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(APPSTREAM REQUIRED IMPORTED_TARGET appstream)
find_package(Gettext REQUIRED)

# Soft reboots came with systemd 254. Upsy also checks this while running, in
# case the packages are used with an older systemd than they were built with.
if(UPDATER_SINGLE_RESTART STREQUAL "auto")
    pkg_check_modules(SYSTEMD QUIET systemd)
    if(SYSTEMD_FOUND AND SYSTEMD_VERSION VERSION_GREATER_EQUAL 254)
        set(SINGLE_RESTART ON)
    else()
        set(SINGLE_RESTART OFF)
    endif()
else()
    set(SINGLE_RESTART ${UPDATER_SINGLE_RESTART})
endif()
add_feature_info("Single restart" SINGLE_RESTART "needs systemd 254 or newer, found: ${SYSTEMD_VERSION}")
include(cmake/TranslateMetadata.cmake)

# po/<language>/<domain>.po becomes <language>/LC_MESSAGES/<domain>.mo.
file(GLOB translations CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/po/*/*.po")
if(translations)
    ki18n_install(po)
endif()

if(logo_file)
    install(FILES "${logo_file}" DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps RENAME upsy.svg)
endif()

add_subdirectory(src/core)
add_subdirectory(src/settings)
add_subdirectory(src/daemon)

if(BUILD_PLASMA)
    find_package(Qt6 6.6 REQUIRED COMPONENTS Svg Qml)
    find_package(KF6 6.0 REQUIRED COMPONENTS KCMUtils)
    find_package(KF6Kirigami REQUIRED)
    find_package(Plasma 6.0 REQUIRED)
    add_subdirectory(src/applet)
    add_subdirectory(src/kcm)
endif()

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
