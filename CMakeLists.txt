cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(espicu)

# MicroLink's bounded hostname copies trip this warning at -O2.
idf_component_get_property(microlink camm2325__microlink COMPONENT_LIB)
target_compile_options(${microlink} PRIVATE -Wno-stringop-truncation -include ${CMAKE_SOURCE_DIR}/main/microlink_tuning.h)

# MicroLink hardcodes WireGuard's well-known port. Build copies of the two files that set it with TS_PORT
# from main/config.h instead.
get_target_property(sources ${microlink} SOURCES)
foreach(name microlink.c ml_wg_mgr.c)
    set(copy "${CMAKE_BINARY_DIR}/microlink_port/${name}")
    foreach(source IN LISTS sources)
        if(source MATCHES "/src/${name}$")
            file(READ "${source}" code)
            string(REPLACE "htons(51820)" "htons(TS_PORT)" code "${code}")
            string(REPLACE "= 51820;" "= TS_PORT;" code "${code}")
            file(CONFIGURE OUTPUT "${copy}" CONTENT "${code}" @ONLY)
            list(REMOVE_ITEM sources "${source}")
        endif()
    endforeach()
    list(APPEND sources "${copy}")
endforeach()
set_property(TARGET ${microlink} PROPERTY SOURCES ${sources})
