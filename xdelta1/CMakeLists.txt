cmake_minimum_required(VERSION 3.20)

project(xdelta VERSION 1.2.2 LANGUAGES C)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0 gmodule-2.0)
find_package(ZLIB REQUIRED)

option(XD1_WERROR "Treat compiler warnings as errors" OFF)

set(XD1_WERROR_FLAGS "")
if(XD1_WERROR)
  if(MSVC)
    set(XD1_WERROR_FLAGS /WX)
  elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(XD1_WERROR_FLAGS
      -Werror
      -Wall
      -Wextra
      -Wformat=2
      -Wimplicit-fallthrough
      -Wmissing-prototypes
      -Wpointer-arith
      -Wpedantic
      -Wshadow
      -Wvla
    )
  endif()
endif()

configure_file(cmake/config.h.in config.h)

set(EDSIO_SOURCES
  libedsio/base64.c
  libedsio/default.c
  libedsio/edsio.c
  libedsio/edsio_edsio.c
  libedsio/fh.c
  libedsio/generic.c
  libedsio/library.c
  libedsio/maketime.c
  libedsio/md5c.c
  libedsio/partime.c
  libedsio/sha.c
  libedsio/simple.c
)

add_library(edsio STATIC ${EDSIO_SOURCES})
target_compile_options(edsio PRIVATE ${XD1_WERROR_FLAGS})
target_include_directories(edsio
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libedsio>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/xdelta>
)
target_link_libraries(edsio PUBLIC PkgConfig::GLIB)

add_library(xdelta_lib xdelta.c xdapply.c xd_edsio.c)
set_target_properties(xdelta_lib PROPERTIES OUTPUT_NAME xdelta)
target_compile_options(xdelta_lib PRIVATE ${XD1_WERROR_FLAGS})
target_include_directories(xdelta_lib
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libedsio>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/xdelta>
)
target_link_libraries(xdelta_lib PUBLIC edsio)

add_executable(xdelta xdmain.c getopt.c getopt1.c)
target_compile_options(xdelta PRIVATE ${XD1_WERROR_FLAGS})
target_link_libraries(xdelta PRIVATE xdelta_lib ZLIB::ZLIB)

if(BUILD_TESTING)
  add_executable(test-uint test/uint.c)
  target_compile_options(test-uint PRIVATE ${XD1_WERROR_FLAGS})
  target_link_libraries(test-uint PRIVATE edsio)
  add_test(NAME edsio-uint COMMAND test-uint)

  add_test(
    NAME compatibility-1.1.4
    COMMAND
      ${CMAKE_COMMAND}
      -DXDELTA=$<TARGET_FILE:xdelta>
      -DFIXTURE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/test/compat/1.1.4
      -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/compatibility-1.1.4.out
      -P ${CMAKE_CURRENT_SOURCE_DIR}/test/compat/verify.cmake
  )
endif()

install(TARGETS xdelta xdelta_lib edsio
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES xdelta.h xd_edsio.h libedsio/edsio.h libedsio/edsio_edsio.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/xdelta
)
