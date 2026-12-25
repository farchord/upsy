# SPDX-License-Identifier: GPL-2.0-or-later
# The user's choices, shared by the app and its System Settings page.
add_library(updatersettings STATIC)
set_target_properties(updatersettings PROPERTIES POSITION_INDEPENDENT_CODE ON)
kconfig_add_kcfg_files(updatersettings updatersettings.kcfgc GENERATE_MOC)
target_include_directories(updatersettings PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(updatersettings PUBLIC KF6::ConfigGui)
