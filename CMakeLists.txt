cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(SUBS_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_subs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_text.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_srt.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_xml.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_ttml.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_ebu.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_scc.c
        ${CMAKE_CURRENT_SOURCE_DIR}/subs_libc.c
)

SET(SUBS_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/subs_libc.c PROPERTIES COMPILE_FLAGS "-fno-builtin")

add_filter(subtitles
        "${SUBS_SRC}"
        ""
        []
        ""
        "${SUBS_INC}"
        ""
        "1")
