# SPDX-License-Identifier: GPL-2.0-or-later
add_executable(controllertest controllertest.cpp)
target_link_libraries(controllertest PRIVATE updatecore Qt6::Test)
add_test(NAME controllertest COMMAND controllertest)

add_executable(policytest policytest.cpp)
target_link_libraries(policytest PRIVATE updatecore Qt6::Test)
add_test(NAME policytest COMMAND policytest)

add_executable(outdatedprogramstest outdatedprogramstest.cpp)
target_link_libraries(outdatedprogramstest PRIVATE updatecore Qt6::Test)
add_test(NAME outdatedprogramstest COMMAND outdatedprogramstest)

add_executable(descriptiontexttest descriptiontexttest.cpp)
target_link_libraries(descriptiontexttest PRIVATE updatecore Qt6::Test)
add_test(NAME descriptiontexttest COMMAND descriptiontexttest)

add_executable(failurereporttest failurereporttest.cpp)
target_link_libraries(failurereporttest PRIVATE updatecore Qt6::Test)
add_test(NAME failurereporttest COMMAND failurereporttest)

add_executable(systemabilitiestest systemabilitiestest.cpp)
target_link_libraries(systemabilitiestest PRIVATE updatecore Qt6::Test)
add_test(NAME systemabilitiestest COMMAND systemabilitiestest)

add_executable(releasefindertest releasefindertest.cpp)
target_link_libraries(releasefindertest PRIVATE updatecore Qt6::Test)
add_test(NAME releasefindertest COMMAND releasefindertest)

add_executable(coretranslatortest coretranslatortest.cpp ../src/daemon/coretranslator.cpp)
target_include_directories(coretranslatortest PRIVATE ../src/daemon)
target_compile_definitions(coretranslatortest PRIVATE TRANSLATION_DOMAIN="upsy")
target_link_libraries(coretranslatortest PRIVATE KF6::I18n Qt6::Test)
add_test(NAME coretranslatortest COMMAND coretranslatortest)

# Drives the real PackageKit and really installs updates, so it is not run by
# ctest. Use it in a throwaway container or virtual machine only.
add_executable(packagekitlivecheck packagekitlivecheck.cpp)
target_link_libraries(packagekitlivecheck PRIVATE updatecore)
