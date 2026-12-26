# SPDX-License-Identifier: GPL-2.0-or-later
# The program in the background. It has no window and does not know which desktop
# shows its state.
add_executable(upsy
    main.cpp
    coretranslator.cpp coretranslator.h
    demo.cpp demo.h
    notifier.cpp notifier.h
    sessionrestarter.cpp sessionrestarter.h
    statepresenter.cpp statepresenter.h
    systemguard.cpp systemguard.h
    updateservice.cpp updateservice.h
)
target_compile_definitions(upsy PRIVATE
    TRANSLATION_DOMAIN="upsy"
    UPDATER_VERSION="${PROJECT_VERSION}"
    UPDATER_NAME="${UPDATER_NAME}"
    UPDATER_RELEASES_URL="${UPDATER_RELEASES_URL}"
)
target_link_libraries(upsy PRIVATE
    updatecore
    updatersettings
    Qt6::Gui
    KF6::CoreAddons KF6::I18n KF6::IdleTime KF6::Notifications
)

install(TARGETS upsy ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
foreach(file upsy.notifyrc org.upsy.desktop org.upsy.autostart.desktop
        org.upsy.daemon.service)
    configure_file(${file}.in ${file} @ONLY)
endforeach()
upsy_translate_metadata(${CMAKE_CURRENT_BINARY_DIR}/upsy.notifyrc upsy)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/upsy.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.upsy.daemon.service DESTINATION ${KDE_INSTALL_DBUSSERVICEDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.upsy.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.upsy.autostart.desktop
    DESTINATION ${KDE_INSTALL_AUTOSTARTDIR} RENAME org.upsy.desktop)
if(SINGLE_RESTART)
    # Without this, the updates install on a bare text console after a soft reboot.
    install(FILES plymouth-soft-reboot.conf
        DESTINATION ${KDE_INSTALL_SYSTEMDUNITDIR}/system/plymouth-start.service.d RENAME 50-upsy.conf)
endif()
