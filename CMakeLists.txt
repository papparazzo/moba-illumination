cmake_minimum_required(VERSION 3.25)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_COMPILER "/usr/bin/clang++")

project(moba-illumination VERSION 1.0.0)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Must precede configure_file: config.h uses the install directories
include(GNUInstallDirs)

configure_file(config.h.in config.h)

add_executable(
    moba-illumination

    src/main.cpp
    src/monitor.cpp
    src/msghandler.cpp
    src/serialport.cpp
)

target_compile_options(moba-illumination PRIVATE -Wall -Wextra)

install(TARGETS moba-illumination)
install(FILES config/moba-illumination.service DESTINATION lib/systemd/system)

# Never overwrite a configuration that was adapted on the target system
install(CODE "
    set(conf \"\$ENV{DESTDIR}${CMAKE_INSTALL_FULL_SYSCONFDIR}/moba-illumination.conf\")
    if(NOT EXISTS \"\${conf}\")
        file(INSTALL \"${CMAKE_SOURCE_DIR}/config/moba-illumination.conf\" DESTINATION \"${CMAKE_INSTALL_FULL_SYSCONFDIR}\")
    endif()
")

find_package(PkgConfig REQUIRED)
pkg_check_modules(deps REQUIRED IMPORTED_TARGET glib-2.0)
target_link_libraries(moba-illumination PkgConfig::deps)

find_path(GLIB_INCLUDE_DIR NAMES glib.h PATH_SUFFIXES glib-2.0)

target_include_directories(moba-illumination PUBLIC "${PROJECT_BINARY_DIR}")

target_link_libraries(moba-illumination ncurses)
target_link_libraries(moba-illumination mobacommon)
target_link_libraries(moba-illumination z)
target_link_libraries(moba-illumination ${CMAKE_SOURCE_DIR}/modules/lib-msghandling/libmoba-lib-msghandling.a)

target_include_directories(moba-illumination SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/modules/lib-msghandling/src)
