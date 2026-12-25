# SPDX-License-Identifier: GPL-2.0-or-later
# The widget in the system tray. It shows what the program in the background
# says and passes on what the user picks.
configure_file(metadata.json.in metadata.json @ONLY)
upsy_translate_metadata(${CMAKE_CURRENT_BINARY_DIR}/metadata.json plasma_applet_org.upsy)
plasma_add_applet(org.upsy
    QML_SOURCES
        qml/main.qml
        qml/UpdatesView.qml
    CPP_SOURCES
        stateicons.cpp stateicons.h
        updateclient.cpp updateclient.h
    GENERATE_APPLET_CLASS
)

# An icon setting is either a theme icon name or a file, which gets embedded.
# Returns what the program should load at run time.
function(updater_icon out setting alias)
    set(file "${setting}")
    if(file AND NOT IS_ABSOLUTE "${file}")
        set(file "${CMAKE_SOURCE_DIR}/${file}")
    endif()
    if(setting AND EXISTS "${file}" AND NOT IS_DIRECTORY "${file}")
        get_filename_component(ext "${file}" LAST_EXT)
        set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${alias}${ext}")
        qt_add_resources(org.upsy "icon_${alias}" PREFIX "/icons" FILES "${file}")
        set(${out} ":/icons/${alias}${ext}" PARENT_SCOPE)
    elseif(setting MATCHES "[/.](svg|svgz|png)$|/")
        message(FATAL_ERROR "Icon file not found: ${setting}")
    else()
        set(${out} "${setting}" PARENT_SCOPE)
    endif()
endfunction()

updater_icon(TRAY_LOGO "${UPDATER_TRAY_LOGO}" logo)
set(TRAY_LOGO_SYMBOLIC false)
if(UPDATER_TRAY_LOGO MATCHES "-symbolic(\\.[a-z]+)?$")
    set(TRAY_LOGO_SYMBOLIC true)
endif()

set(STATE_ICON_ROWS "")
foreach(state IN LISTS UPDATER_STATES)
    string(TOUPPER "${state}" var)
    string(REPLACE "-" "_" var "${var}")
    updater_icon(STATE_ICON "${UPDATER_ICON_${var}}" "state-${state}")
    string(APPEND STATE_ICON_ROWS "    {\"${state}\", \"${STATE_ICON}\"},\n")

    set(badge "${UPDATER_BADGE_DIR}/${state}.svg")
    if(NOT EXISTS "${badge}")
        message(FATAL_ERROR "Missing badge: ${badge}")
    endif()
    set_source_files_properties("${badge}" PROPERTIES QT_RESOURCE_ALIAS "${state}.svg")
    list(APPEND badges "${badge}")
endforeach()
qt_add_resources(org.upsy "badges" PREFIX "/badges" FILES ${badges})

configure_file(branding.h.in branding.h @ONLY)
target_include_directories(org.upsy PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(org.upsy PRIVATE TRANSLATION_DOMAIN="plasma_applet_org.upsy")
target_link_libraries(org.upsy PRIVATE
    Plasma::Plasma
    Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Svg
    KF6::I18n
)
