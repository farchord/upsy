# SPDX-License-Identifier: GPL-2.0-or-later
# upsy_translate_metadata(<file> <domain>)
#
# Adds the translations from po/<language>/<domain>.po to a .json or .notifyrc
# file in the build directory. Unlike the texts in the code, which come from .mo
# files at run time, KDE reads these from the file itself, as "Name[fr]".
function(upsy_translate_metadata file domain)
    file(GLOB translations CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/po/*/${domain}.po")
    if(NOT translations)
        return()
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${translations})

    # msgfmt cannot handle JSON, but desktop files.
    set(input "${file}.in.desktop")
    set(output "${file}.out.desktop")
    if(file MATCHES "\\.json$")
        file(READ "${file}" json)
        string(JSON description GET "${json}" KPlugin Description)
        string(JSON keywords ERROR_VARIABLE none GET "${json}" X-KDE-Keywords)
        set(entries "[Desktop Entry]\nDescription=${description}\n")
        if(NOT none)
            string(APPEND entries "X-KDE-Keywords=${keywords}\n")
        endif()
        file(WRITE "${input}" "${entries}")
    else()
        configure_file("${file}" "${input}" COPYONLY)
    endif()

    foreach(translation IN LISTS translations)
        get_filename_component(language "${translation}" DIRECTORY)
        get_filename_component(language "${language}" NAME)
        execute_process(
            COMMAND "${GETTEXT_MSGFMT_EXECUTABLE}" --desktop "--locale=${language}" "--template=${input}"
                --keyword= --keyword=Name --keyword=Description --keyword=X-KDE-Keywords
                "--output-file=${output}" "${translation}"
            RESULT_VARIABLE failed)
        if(failed)
            message(FATAL_ERROR "Could not add ${translation} to ${file}")
        endif()
        file(RENAME "${output}" "${input}") # the next language goes on top
    endforeach()

    if(NOT file MATCHES "\\.json$")
        file(RENAME "${input}" "${file}")
        return()
    endif()
    file(STRINGS "${input}" lines REGEX "^[A-Za-z-]+\\[[^]]+\\]=" ENCODING UTF-8)
    foreach(line IN LISTS lines)
        string(REGEX MATCH "^([^=]+)=(.*)$" none "${line}")
        set(key "${CMAKE_MATCH_1}")
        string(REPLACE "\\" "\\\\" value "${CMAKE_MATCH_2}")
        string(REPLACE "\"" "\\\"" value "${value}")
        if(key MATCHES "^Description")
            string(JSON json SET "${json}" KPlugin "${key}" "\"${value}\"")
        else()
            string(JSON json SET "${json}" "${key}" "\"${value}\"")
        endif()
    endforeach()
    file(WRITE "${file}" "${json}\n")
endfunction()
