cmake_minimum_required(VERSION 3.16)

# Central version file (SemVer: MAJOR.MINOR.PATCH)
set(PROJECT_VER_FILE "${CMAKE_CURRENT_LIST_DIR}/VERSION")
if(EXISTS "${PROJECT_VER_FILE}")
    file(READ "${PROJECT_VER_FILE}" PROJECT_VER)
    string(STRIP "${PROJECT_VER}" PROJECT_VER)
    # VERSION 파일 변경 시 cmake 가 자동 재구성되도록 의존성 등록.
    # 이게 없으면 ninja 가 build.ninja 의 stale APP_VERSION 을 그대로 사용한다.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_VER_FILE}")
else()
    set(PROJECT_VER "0.1.0")
endif()

if(NOT PROJECT_VER MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Invalid VERSION format: '${PROJECT_VER}' (expected MAJOR.MINOR.PATCH)")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(ZeroSensorBLE)
