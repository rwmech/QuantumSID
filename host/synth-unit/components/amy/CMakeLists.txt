# CMakeLists.txt
# Description: builds AMY from third_party/amy as it is, without the sounds it brings along
# Status: complete
# Required: ESP-IDF 5.4.0, third_party/amy (submodule)
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(amy "${CMAKE_CURRENT_LIST_DIR}/../../../../third_party/amy/src" ABSOLUTE)
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/sources.txt" names REGEX "^[^#]")
set(sources "")
foreach(name ${names})
    if(name STREQUAL "patches.c" AND NOT QSID_UPSTREAM_SOUNDS)
        list(APPEND sources "patches_empty.c")
    else()
        list(APPEND sources "${amy}/${name}")
    endif()
endforeach()

idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS "${amy}"
    PRIV_REQUIRES driver esp_timer
)

# Its asserts name their file. Outside the project ESP-IDF does not shorten the path, and it would
# carry the user name into the image. tools/check_image.py looks for it after every build
get_filename_component(repository "${amy}/../../.." ABSOLUTE)
target_compile_options(${COMPONENT_LIB} PRIVATE -w "-fmacro-prefix-map=${repository}/=")
if(NOT QSID_UPSTREAM_SOUNDS)
    # The samples have no licence of their own, like the patches. See README.md
    target_compile_definitions(${COMPONENT_LIB} PUBLIC AMY_NO_BUILTIN_PCM)
endif()
