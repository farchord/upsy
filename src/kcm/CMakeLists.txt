# SPDX-License-Identifier: GPL-2.0-or-later
# The page in System Settings. Discover's own page is "kcm_updates".
configure_file(kcm_upsy.json.in kcm_upsy.json @ONLY)
upsy_translate_metadata(${CMAKE_CURRENT_BINARY_DIR}/kcm_upsy.json kcm_upsy)
kcmutils_add_qml_kcm(kcm_upsy
    SOURCES updaterkcm.cpp updaterkcm.h
    # It can only read the metadata from the source directory.
    DISABLE_DESKTOP_FILE_GENERATION
)
configure_file(kcm_upsy.desktop.in kcm_upsy.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/kcm_upsy.desktop DESTINATION ${KDE_INSTALL_APPDIR})
kcmutils_generate_module_data(kcm_upsy
    MODULE_DATA_HEADER updaterdata.h
    MODULE_DATA_CLASS_NAME UpdaterData
    SETTINGS_HEADERS updatersettings.h
    SETTINGS_CLASSES UpdaterSettings
)
target_compile_definitions(kcm_upsy PRIVATE TRANSLATION_DOMAIN="kcm_upsy" UPDATER_NAME="${UPDATER_NAME}")
target_link_libraries(kcm_upsy PRIVATE
    updatecore
    updatersettings
    Qt6::Qml
    KF6::I18n
    KF6::KCMUtilsQuick
)
