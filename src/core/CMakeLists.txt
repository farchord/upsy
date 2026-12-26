# SPDX-License-Identifier: GPL-2.0-or-later
# Update logic only. Must not depend on QtGui, QML or KDE Frameworks, so that
# another front end can use it.
add_library(updatecore STATIC
    updatebackend.h
    descriptiontext.cpp descriptiontext.h
    failurereport.cpp failurereport.h
    fakebackend.cpp fakebackend.h
    outdatedprograms.cpp outdatedprograms.h
    packagekitbackend.cpp packagekitbackend.h
    releasefinder.cpp releasefinder.h
    restartguard.h
    restartpackages.cpp restartpackages.h
    restartpolicy.cpp restartpolicy.h
    systemabilities.cpp systemabilities.h
    systemlog.cpp systemlog.h
    updatecontroller.cpp updatecontroller.h
    updatememory.cpp updatememory.h
    updateoptions.h
)
# Also linked into the System Settings page, which is a plugin.
set_target_properties(updatecore PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(updatecore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(updatecore PUBLIC Qt6::Core Qt6::DBus Qt6::Network PK::packagekitqt6 AppStreamQt)
if(SINGLE_RESTART)
    target_compile_definitions(updatecore PUBLIC UPDATER_SINGLE_RESTART)
endif()
