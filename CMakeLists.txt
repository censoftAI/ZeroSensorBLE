cmake_minimum_required(VERSION 3.16)

# Central version file (SemVer: MAJOR.MINOR.PATCH)
set(PROJECT_VER_FILE "${CMAKE_CURRENT_LIST_DIR}/VERSION")
if(EXISTS "${PROJECT_VER_FILE}")
    file(READ "${PROJECT_VER_FILE}" PROJECT_VER)
    string(STRIP "${PROJECT_VER}" PROJECT_VER)
else()
    set(PROJECT_VER "0.1.0")
endif()

if(NOT PROJECT_VER MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Invalid VERSION format: '${PROJECT_VER}' (expected MAJOR.MINOR.PATCH)")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ZeroSensorBLE)
