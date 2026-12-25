# CMake build (2.6.4, VCPKG_CHECK): the library from src/aceapex_api.cpp (target aceapex::aceapex, header aceapex.h) and
# the CLI from the same file with -DACEAPEX_CLI, as the Makefile. No optimisation flags are forced: the build type (or
# the toolchain, vcpkg) decides; an unset build type means Release. zstd: its CMake package when one is installed
# (vcpkg, zstd's own install), else pkg-config. The Makefile stays the reference build of the release packages.
# ACEAPEX_BWT (2.8.0, default ON): the BWT profile, level 22 / header version 5 - the block codec src/bwt and libsais
# (third_party/libsais, Apache-2.0 WITH LLVM-exception) compiled into the library and the CLI; OFF builds them without it
# (level 22 and version 5 refused with ACEAPEX_ERR_DATA, as TurboBench and lzbench build aceapex_api.cpp alone).
cmake_minimum_required(VERSION 3.14)
# One source of the version (2.8.1, SOVER-1): the ACEAPEX_VERSION_* macros of src/aceapex.h, as zstd reads zstd.h. The string
# must agree with MAJOR.MINOR.PATCH - configure stops otherwise.
foreach(_p MAJOR MINOR PATCH)
  file(STRINGS src/aceapex.h _ax_l REGEX "^#define ACEAPEX_VERSION_${_p} +[0-9]+")
  string(REGEX REPLACE ".* ([0-9]+).*" "\\1" ACEAPEX_VERSION_${_p} "${_ax_l}")
endforeach()
set(ACEAPEX_VERSION "${ACEAPEX_VERSION_MAJOR}.${ACEAPEX_VERSION_MINOR}.${ACEAPEX_VERSION_PATCH}")
file(STRINGS src/aceapex.h _ax_ver REGEX "^#define ACEAPEX_VERSION_STRING ")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" _ax_vs "${_ax_ver}")
if(NOT _ax_vs STREQUAL ACEAPEX_VERSION)
  message(FATAL_ERROR "src/aceapex.h: ACEAPEX_VERSION_STRING \"${_ax_vs}\" differs from MAJOR.MINOR.PATCH ${ACEAPEX_VERSION}")
endif()
project(aceapex VERSION ${ACEAPEX_VERSION} LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
option(ACEAPEX_BUILD_CLI "Build the aceapex command-line tool" ON)
option(ACEAPEX_BWT "Build the BWT profile (level 22, header version 5) with libsais" ON)
set(ACEAPEX_BWT_SOURCES)
if(ACEAPEX_BWT)
  enable_language(C)
  set(ACEAPEX_BWT_SOURCES src/bwt/archive_h23.cpp src/bwt/entropy_qf.cpp src/bwt/entropy_v3.cpp src/bwt/library_bwt.cpp
                          src/bwt/preprocess.cpp third_party/libsais/src/libsais.c)
endif()
if(ACEAPEX_BWT)   # BWT-1 B4: the block codec at -O2 (-O3 cost the QFCdf decoder ~2.6 % D); the last -O wins for GCC and Clang
  set_source_files_properties(src/bwt/archive_h23.cpp src/bwt/entropy_qf.cpp src/bwt/entropy_v3.cpp src/bwt/library_bwt.cpp src/bwt/preprocess.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-O2>")
endif()
function(aceapex_bwt tgt)
  if(ACEAPEX_BWT)
    target_compile_definitions(${tgt} PRIVATE AX_BWT)
    target_include_directories(${tgt} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libsais/include)
  else()
    target_compile_definitions(${tgt} PRIVATE AX_NO_BWT)   # OFF stays without the codec (src/ax_bwt_cfg.h would embed it)
  endif()
endfunction()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

set(ACEAPEX_ZSTD_CONFIG OFF)
find_package(zstd CONFIG QUIET)
if(TARGET zstd::libzstd)
  set(ACEAPEX_ZSTD zstd::libzstd)
elseif(TARGET zstd::libzstd_shared)
  set(ACEAPEX_ZSTD zstd::libzstd_shared)
elseif(TARGET zstd::libzstd_static)
  set(ACEAPEX_ZSTD zstd::libzstd_static)
endif()
if(ACEAPEX_ZSTD)
  set(ACEAPEX_ZSTD_CONFIG ON)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(ZSTD REQUIRED libzstd)
endif()

function(aceapex_link_zstd tgt)
  if(ACEAPEX_ZSTD_CONFIG)
    target_link_libraries(${tgt} PRIVATE ${ACEAPEX_ZSTD})
  else()
    target_include_directories(${tgt} PRIVATE ${ZSTD_INCLUDE_DIRS})
    target_link_directories(${tgt} PUBLIC ${ZSTD_LIBRARY_DIRS})
    target_link_libraries(${tgt} PRIVATE ${ZSTD_LIBRARIES})
  endif()
endfunction()

add_library(aceapex src/aceapex_api.cpp ${ACEAPEX_BWT_SOURCES})
add_library(aceapex::aceapex ALIAS aceapex)
# Shared library names (2.8.1, SOVER-1), as zstd and lz4: libaceapex.so.2.8.1, SONAME libaceapex.so.2 (the major version).
set_target_properties(aceapex PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
target_compile_features(aceapex PUBLIC cxx_std_17)
target_include_directories(aceapex PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(aceapex PUBLIC Threads::Threads)
aceapex_link_zstd(aceapex)
aceapex_bwt(aceapex)

if(ACEAPEX_BUILD_CLI)
  add_executable(aceapex_cli src/aceapex_api.cpp ${ACEAPEX_BWT_SOURCES})
  set_target_properties(aceapex_cli PROPERTIES OUTPUT_NAME aceapex)
  target_compile_definitions(aceapex_cli PRIVATE ACEAPEX_CLI)
  target_compile_features(aceapex_cli PRIVATE cxx_std_17)
  target_include_directories(aceapex_cli PRIVATE src)
  target_link_libraries(aceapex_cli PRIVATE Threads::Threads)
  aceapex_link_zstd(aceapex_cli)
  aceapex_bwt(aceapex_cli)
  install(TARGETS aceapex_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(TARGETS aceapex EXPORT aceapex-targets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES src/aceapex.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
# 2.9.2 (DOOR-2A): a C99 region-read example that builds against the installed package (pkg-config or find_package).
install(FILES examples/region_read/region_read.c examples/region_read/CMakeLists.txt
        DESTINATION ${CMAKE_INSTALL_DATADIR}/aceapex/examples/region_read)
install(EXPORT aceapex-targets NAMESPACE aceapex:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aceapex)
configure_package_config_file(cmake/aceapex-config.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/aceapex-config.cmake
                              INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aceapex)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aceapex-config-version.cmake COMPATIBILITY SameMinorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aceapex-config.cmake ${CMAKE_CURRENT_BINARY_DIR}/aceapex-config-version.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aceapex)
# pkg-config (2.8.1, SOVER-1): lib/pkgconfig/aceapex.pc. Paths relative to ${prefix} when the install dirs are relative (a
# relocated prefix keeps working); the static library needs zstd, threads and the C++ runtime (Requires.private / Libs.private).
foreach(_d LIBDIR INCLUDEDIR)
  if(IS_ABSOLUTE "${CMAKE_INSTALL_${_d}}")
    set(ACEAPEX_PC_${_d} "${CMAKE_INSTALL_${_d}}")
  else()
    set(ACEAPEX_PC_${_d} "\${prefix}/${CMAKE_INSTALL_${_d}}")
  endif()
endforeach()
set(ACEAPEX_PC_LIBS_PRIVATE "${CMAKE_THREAD_LIBS_INIT}")
foreach(_l ${CMAKE_CXX_IMPLICIT_LINK_LIBRARIES})
  if(_l MATCHES "^(stdc\\+\\+|c\\+\\+|m)$")
    string(APPEND ACEAPEX_PC_LIBS_PRIVATE " -l${_l}")
  endif()
endforeach()
string(STRIP "${ACEAPEX_PC_LIBS_PRIVATE}" ACEAPEX_PC_LIBS_PRIVATE)
configure_file(cmake/aceapex.pc.in ${CMAKE_CURRENT_BINARY_DIR}/aceapex.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aceapex.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
