# SDL2 for the PlayStation 4 (OpenOrbis toolchain) - libSDL2.a with the orbis video, joystick and
# audio drivers.
#
#   cmake -S <sdl2>/orbis -B build -DCMAKE_TOOLCHAIN_FILE=$ORBIS_KIT_DIR/cmake/ps4-openorbis.cmake
#   cmake --build build
#
# or, from a game's build:
#
#   add_subdirectory(<sdl2>/orbis SDL2)
#   target_link_libraries(mygame PRIVATE SDL2::SDL2-static)
#
# or - the way a project that has never heard of this fork consumes it - install it once as a portlib
# and let find_package() do the rest:
#
#   cmake --install build          # into ORBIS_PORTLIBS_DIR; see THE PORTLIB PACKAGE at the bottom
#   ... and in the other project:  find_package(SDL2 REQUIRED)
#                                  target_link_libraries(mygame PRIVATE SDL2::SDL2)
#
# ⚠ THIS EXISTS INSTEAD OF A PATCH TO SDL'S OWN CMakeLists.txt, AND THAT IS THE POINT OF THE FORK.
# Upstream's build keys every decision off CMAKE_SYSTEM_NAME, and this target is Generic with an
# x86_64-pc-freebsd12-elf triple over musl headers - an arm that would be several hundred lines in a
# 150 KiB file and a merge conflict on every rebase. Ten upstream files carry 39 lines between them
# (three bootstrap arrays, three extern declarations, one controller mapping, the config selector,
# two static-EGL conditionals and one errno guard); everything else this port needs is in files that
# did not exist upstream. Rebasing onto a later release-2.x tag is re-applying those 39 lines.
#
# ⚠ SDL'S CONFIGURATION IS include/SDL_config_orbis.h, NOT A GENERATED HEADER. include/SDL_config.h
# selects it on __ORBIS__, the way it selects the other console ports' static configs. Nothing here
# writes an SDL_config.h, so a consumer compiling its own TUs against this checkout's include/ sees
# exactly what the library saw - provided it also gets the three switches below, which is why they
# are PUBLIC compile definitions.

cmake_minimum_required(VERSION 3.16)

# CMake reads CMAKE_TOOLCHAIN_FILE when project() runs, so PS4 does not exist before this line and a
# guard placed above it could only ever fire.
project(SDL2_orbis C)

if(NOT PS4)
  message(FATAL_ERROR
    "configure with -DCMAKE_TOOLCHAIN_FILE=<kit>/cmake/ps4-openorbis.cmake. This directory builds "
    "SDL2 for the console only; for a host build use SDL's own CMakeLists.txt one level up.")
endif()

get_filename_component(SDL_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

option(SDL_ORBIS_AUDIO    "build src/audio/orbis (sceAudioOut) instead of dummy audio only" ON)
option(SDL_ORBIS_JOYSTICK "build src/joystick/orbis (libScePad) instead of the dummy joystick" ON)
option(SDL_ORBIS_VIDEO    "build src/video/orbis (Mesa EGL) instead of dummy video only" ON)

# Mesa's include/ carries the EGL, GL, GLES2 and KHR headers the console's GL stack is built from.
# SDL vendors its own copies under src/video/khronos, which are enough to compile the driver, but a
# game links against Mesa - so where a checkout is available its headers go first and the library is
# compiled against the same declarations it will be linked to.
set(ORBIS_MESA_SRC "$ENV{ORBIS_MESA_SRC}" CACHE PATH "mesa-ps4 source checkout (for its include/)")
if(NOT ORBIS_MESA_SRC AND DEFINED ENV{ORBIS_MESA_DIR})
  set(ORBIS_MESA_SRC "$ENV{ORBIS_MESA_DIR}")
endif()

set(SDL_SRC_GLOBS
  ${SDL_DIR}/src/*.c
  ${SDL_DIR}/src/atomic/*.c
  ${SDL_DIR}/src/audio/*.c
  ${SDL_DIR}/src/audio/dummy/*.c
  ${SDL_DIR}/src/audio/disk/*.c
  ${SDL_DIR}/src/cpuinfo/*.c
  ${SDL_DIR}/src/dynapi/*.c
  ${SDL_DIR}/src/events/*.c
  ${SDL_DIR}/src/file/*.c
  ${SDL_DIR}/src/filesystem/dummy/*.c
  ${SDL_DIR}/src/haptic/*.c
  ${SDL_DIR}/src/haptic/dummy/*.c
  ${SDL_DIR}/src/hidapi/SDL_hidapi.c
  ${SDL_DIR}/src/joystick/*.c
  ${SDL_DIR}/src/libm/*.c
  ${SDL_DIR}/src/loadso/dummy/*.c
  ${SDL_DIR}/src/locale/*.c
  ${SDL_DIR}/src/locale/dummy/*.c
  ${SDL_DIR}/src/misc/*.c
  ${SDL_DIR}/src/misc/dummy/*.c
  ${SDL_DIR}/src/power/*.c
  ${SDL_DIR}/src/render/*.c
  ${SDL_DIR}/src/render/software/*.c
  ${SDL_DIR}/src/sensor/*.c
  ${SDL_DIR}/src/sensor/dummy/*.c
  ${SDL_DIR}/src/stdlib/*.c
  ${SDL_DIR}/src/thread/*.c
  ${SDL_DIR}/src/thread/pthread/SDL_syscond.c
  ${SDL_DIR}/src/thread/pthread/SDL_sysmutex.c
  ${SDL_DIR}/src/thread/pthread/SDL_systhread.c
  ${SDL_DIR}/src/thread/pthread/SDL_systls.c
  # ⚠ NOT pthread/SDL_syssem.c. The SDK's sem_init/sem_wait are wrappers over FreeBSD's ksem_* and
  # every call fails with EINVAL on the console, while returning success in the emulator. The
  # generic mutex+condvar semaphore is built instead, and HAVE_SEM_TIMEDWAIT is left undefined.
  ${SDL_DIR}/src/thread/generic/SDL_syssem.c
  ${SDL_DIR}/src/timer/*.c
  ${SDL_DIR}/src/timer/unix/*.c
  ${SDL_DIR}/src/video/*.c
  ${SDL_DIR}/src/video/dummy/*.c
  ${SDL_DIR}/src/video/yuv2rgb/*.c)

if(SDL_ORBIS_AUDIO)
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/audio/orbis/*.c)
endif()
if(SDL_ORBIS_JOYSTICK)
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/joystick/orbis/*.c)
else()
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/joystick/dummy/*.c)
endif()
if(SDL_ORBIS_VIDEO)
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/video/orbis/*.c ${SDL_DIR}/src/render/opengles2/*.c)
endif()

file(GLOB SDL_SOURCES CONFIGURE_DEPENDS ${SDL_SRC_GLOBS})

add_library(SDL2-static STATIC ${SDL_SOURCES})
set_target_properties(SDL2-static PROPERTIES OUTPUT_NAME SDL2)
add_library(SDL2::SDL2-static ALIAS SDL2-static)

# ⚠ BUILD_INTERFACE / INSTALL_INTERFACE, NOT A BARE PATH, and the reason is the whole point of the
# package below. A bare "${SDL_DIR}/include" is what an add_subdirectory() consumer needs, and it is
# also what install(EXPORT) writes into SDL2staticTargets.cmake verbatim - so a stranger who installed
# the portlib and kept the checkout would compile against the SOURCE headers while believing the
# package was in use, and one who deleted the checkout would get -I<a path that is gone>. Both are
# silent. These two generator expressions keep the two audiences apart; the installed target carries
# only paths inside the prefix, and orbis/test/package-consumer proves it by building with no view of
# this tree at all.
target_include_directories(SDL2-static
  PUBLIC  "$<BUILD_INTERFACE:${SDL_DIR}/include>"
          "$<INSTALL_INTERFACE:include>"
          "$<INSTALL_INTERFACE:include/SDL2>"
  PRIVATE "${SDL_DIR}/src" "${SDL_DIR}/src/video/khronos")
if(ORBIS_MESA_SRC AND EXISTS "${ORBIS_MESA_SRC}/include/EGL/egl.h")
  # -I is searched ahead of every -isystem the toolchain file adds, including the SDK's include
  # directory, which carries Piglet's own EGL and GLES2 headers.
  target_include_directories(SDL2-static BEFORE PRIVATE "${ORBIS_MESA_SRC}/include")
  message(STATUS "SDL2/orbis: EGL headers from ${ORBIS_MESA_SRC}/include")
else()
  message(STATUS "SDL2/orbis: EGL headers from SDL's own src/video/khronos (no ORBIS_MESA_SRC)")
endif()

# PUBLIC: SDL_config_orbis.h reads these, so a consumer TU that includes SDL.h has to be given the
# same three values or it compiles against a different SDL than the one it links.
#
# ⚠ PLAIN 0/1 RATHER THAN $<BOOL:...>. The values are written out three more times below - into the
# exported target's INTERFACE_COMPILE_DEFINITIONS, into sdl2.pc's Cflags and into sdl2-config
# --cflags - and a generator expression is copied into the exported file unevaluated. It would still
# work, but the .pc cannot hold one, and a package whose four copies of the same switch are not
# literally the same text is a package that will one day disagree with itself.
foreach(_sw AUDIO JOYSTICK VIDEO)
  if(SDL_ORBIS_${_sw})
    set(SDL_ORBIS_ENABLE_${_sw} 1)
  else()
    set(SDL_ORBIS_ENABLE_${_sw} 0)
  endif()
endforeach()

target_compile_definitions(SDL2-static PUBLIC
  SDL_ORBIS_ENABLE_AUDIO=${SDL_ORBIS_ENABLE_AUDIO}
  SDL_ORBIS_ENABLE_JOYSTICK=${SDL_ORBIS_ENABLE_JOYSTICK}
  SDL_ORBIS_ENABLE_VIDEO=${SDL_ORBIS_ENABLE_VIDEO})

# ⚠ SDL_dynapi.h has no command-line switch, but it honours "this platform needs dlopen and has
# none", which is exactly this target: there is no dynamic loading into a fake-signed eboot.
target_compile_definitions(SDL2-static PRIVATE DYNAPI_NEEDS_DLOPEN=1)

target_compile_options(SDL2-static PRIVATE -Wno-declaration-after-statement)

# ⚠ NAMED HERE, NOT LEFT TO THE CONSUMER: each driver is useless without its stub library, and a
# missing one surfaces as an undefined symbol at the final link of a title, far from the driver that
# needed it. INTERFACE so they travel to the executable's link line through this target.
#
# Collected into one list rather than attached in three calls because the list is needed twice: once
# on the target, and once as sdl2.pc's Libs / sdl2-config --static-libs, where a pkg-config consumer
# reads it. REMOVE_DUPLICATES because -lSceUserService is asked for by both audio and joystick.
set(SDL_ORBIS_SCE_LIBS "")
if(SDL_ORBIS_AUDIO)
  list(APPEND SDL_ORBIS_SCE_LIBS -lSceAudioOut -lSceUserService)
endif()
if(SDL_ORBIS_JOYSTICK)
  list(APPEND SDL_ORBIS_SCE_LIBS -lScePad -lSceUserService)
endif()
if(SDL_ORBIS_VIDEO)
  # The GL stack itself (Mesa's libEGL.a, libgallium, RADV) is the title's link line, not SDL's:
  # it has to be one --start-group with --whole-archive on the ICD, which only the executable can
  # arrange. libSceVideoOut and libSceGnmDriver are what Mesa's wsi_orbis calls.
  list(APPEND SDL_ORBIS_SCE_LIBS -lSceVideoOut -lSceGnmDriver -lSceSystemService)
endif()
if(SDL_ORBIS_SCE_LIBS)
  list(REMOVE_DUPLICATES SDL_ORBIS_SCE_LIBS)
  target_link_libraries(SDL2-static INTERFACE ${SDL_ORBIS_SCE_LIBS})
endif()

# ==================================================================================================
# THE PORTLIB PACKAGE
#
# Everything below produces, in one install prefix, the six things a stranger's build system looks
# for when it says find_package(SDL2) or pkg-config sdl2 - and nothing that mentions this checkout:
#
#   include/SDL2/*.h                         the whole public API, SDL_config.h and SDL_config_orbis.h
#   lib/libSDL2.a                            the archive this file builds
#   lib/cmake/SDL2/SDL2Config.cmake          UPSTREAM'S OWN SDL2Config.cmake.in, configured
#   lib/cmake/SDL2/SDL2ConfigVersion.cmake
#   lib/cmake/SDL2/SDL2staticTargets.cmake   SDL2::SDL2-static, and SDL2::SDL2 through the config file
#   lib/pkgconfig/sdl2.pc                    upstream's own sdl2.pc.in, configured
#   bin/sdl2-config                          upstream's own sdl2-config.in, configured
#
# ⚠ THE CONFIG FILE, THE .pc AND sdl2-config ARE UPSTREAM'S TEMPLATES, NOT OURS. That is deliberate
# and it is the only reason a stranger's CMakeLists.txt works unchanged: their file was written
# against the names upstream's package publishes, not against ours. In particular
# SDL2Config.cmake.in ends with a block that defines SDL2::SDL2 as an alias of SDL2::SDL2-static
# when only the static library was installed, and SDL2_LIBRARIES / SDL2_INCLUDE_DIRS for the
# autotools-era spellings. Panda3DS's USE_SYSTEM_SDL2 arm links SDL2::SDL2 (CMakeLists.txt:182-183);
# a hand-written 20-line config file of the shape emscripten ships would not have satisfied it.
# Hand-writing these three would also mean rewriting them on every rebase.
#
# ⚠ AND THE THREE SWITCHES TRAVEL WITH THE PACKAGE, IN ALL OF THEM. SDL_config_orbis.h is gated on
# SDL_ORBIS_ENABLE_{AUDIO,JOYSTICK,VIDEO}; a consumer that compiles its own TUs against these headers
# without those defines gets SDL_AUDIO_DRIVER_ORBIS, SDL_JOYSTICK_ORBIS and SDL_VIDEO_DRIVER_ORBIS
# all undefined, which changes declarations and struct layouts between the consumer and libSDL2.a
# with no diagnostic anywhere. They are PUBLIC on the target (so they land in
# INTERFACE_COMPILE_DEFINITIONS of the exported one), and they are also written into sdl2.pc's
# Cflags and into sdl2-config --cflags, because a pkg-config consumer never reads the CMake package.
# orbis/test/package-consumer/main.c is an #error unless all three arrive.
# ==================================================================================================

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_sdl_orbis_install_default ON)
else()
  # add_subdirectory() from a game's build: its `cmake --install` should not start writing an SDL2
  # package into the game's prefix.
  set(_sdl_orbis_install_default OFF)
endif()
option(SDL_ORBIS_INSTALL "generate the install/export rules for the SDL2 portlib package"
       ${_sdl_orbis_install_default})

if(SDL_ORBIS_INSTALL)
  # The version is read out of the headers, not written down here, so that a rebase onto a later
  # release-2.x tag moves SDL2ConfigVersion.cmake and sdl2.pc with it and cannot leave them behind.
  # ⚠ A find_package(SDL2 2.32.10 REQUIRED) with a stale version file is a refusal to configure with
  # no hint of where the number came from.
  set(SDL_VERSION_MAJOR "")
  set(SDL_VERSION_MINOR "")
  set(SDL_VERSION_MICRO "")
  file(STRINGS "${SDL_DIR}/include/SDL_version.h" _sdl_version_lines
       REGEX "^#define[ \t]+SDL_(MAJOR_VERSION|MINOR_VERSION|PATCHLEVEL)[ \t]+[0-9]+")
  foreach(_line IN LISTS _sdl_version_lines)
    if(_line MATCHES "SDL_MAJOR_VERSION[ \t]+([0-9]+)")
      set(SDL_VERSION_MAJOR "${CMAKE_MATCH_1}")
    elseif(_line MATCHES "SDL_MINOR_VERSION[ \t]+([0-9]+)")
      set(SDL_VERSION_MINOR "${CMAKE_MATCH_1}")
    elseif(_line MATCHES "SDL_PATCHLEVEL[ \t]+([0-9]+)")
      set(SDL_VERSION_MICRO "${CMAKE_MATCH_1}")
    endif()
  endforeach()
  if(SDL_VERSION_MAJOR STREQUAL "" OR SDL_VERSION_MINOR STREQUAL "" OR SDL_VERSION_MICRO STREQUAL "")
    message(FATAL_ERROR
      "could not read SDL_MAJOR_VERSION/SDL_MINOR_VERSION/SDL_PATCHLEVEL out of "
      "${SDL_DIR}/include/SDL_version.h. The package's version file and sdl2.pc are generated from "
      "those three lines; nothing here may guess them.")
  endif()
  set(SDL_VERSION "${SDL_VERSION_MAJOR}.${SDL_VERSION_MINOR}.${SDL_VERSION_MICRO}")

  # ⚠ lib/, PINNED BEFORE GNUInstallDirs GETS A CHANCE TO SAY lib64. GNUInstallDirs answers with the
  # HOST's convention, so the same package would install to portlibs/lib on this Mac and to
  # portlibs/lib64 on a Fedora runner - while ps4-openorbis.cmake looks in portlibs/lib/pkgconfig for
  # the .pc either way, and the bundle stages one fixed layout. This prefix belongs to the target, and
  # the target's layout is not the host's business.
  set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "the portlib prefix's layout is fixed; see the comment")
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)

  # ⚠ THE DEFAULT PREFIX IS THE TOOLCHAIN'S PORTLIBS PREFIX, NOT /usr/local. ORBIS_PORTLIBS_DIR is
  # set by cmake/ps4-openorbis.cmake, which is also what puts that prefix on CMAKE_PREFIX_PATH and in
  # PKG_CONFIG_LIBDIR - so `cmake --install build` with no -DCMAKE_INSTALL_PREFIX lands exactly where
  # the next build will look, and an install of a cross-compiled static library can never end up in
  # the host's /usr/local/lib where a host build might link it.
  if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT AND ORBIS_PORTLIBS_DIR)
    set(CMAKE_INSTALL_PREFIX "${ORBIS_PORTLIBS_DIR}" CACHE PATH "" FORCE)
    message(STATUS "SDL2/orbis: install prefix defaulted to the portlibs prefix ${CMAKE_INSTALL_PREFIX}")
  endif()

  set(SDL_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/SDL2"
      CACHE STRING "where SDL2Config.cmake is installed, relative to the prefix")

  install(TARGETS SDL2-static
          EXPORT SDL2staticTargets
          ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  install(EXPORT SDL2staticTargets
          FILE SDL2staticTargets.cmake
          NAMESPACE SDL2::
          DESTINATION "${SDL_INSTALL_CMAKEDIR}")

  # Every public header, including the two that make this a PS4 SDL: SDL_config.h (the selector,
  # which takes its __ORBIS__ arm) and SDL_config_orbis.h (the configuration itself). Upstream
  # installs a GENERATED SDL_config.h here instead and filters these out; this port has no generated
  # header at all, which is why the glob is the right list and why a consumer sees exactly the
  # declarations the archive was compiled from.
  file(GLOB SDL_PUBLIC_HEADERS "${SDL_DIR}/include/*.h")
  install(FILES ${SDL_PUBLIC_HEADERS} DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/SDL2")

  configure_package_config_file("${SDL_DIR}/SDL2Config.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/SDL2Config.cmake"
    PATH_VARS CMAKE_INSTALL_PREFIX CMAKE_INSTALL_FULL_BINDIR CMAKE_INSTALL_FULL_INCLUDEDIR
              CMAKE_INSTALL_FULL_LIBDIR
    INSTALL_DESTINATION "${SDL_INSTALL_CMAKEDIR}")
  write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/SDL2ConfigVersion.cmake"
    VERSION "${SDL_VERSION}"
    COMPATIBILITY AnyNewerVersion)
  install(FILES
            "${CMAKE_CURRENT_BINARY_DIR}/SDL2Config.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/SDL2ConfigVersion.cmake"
            "${SDL_DIR}/cmake/sdlfind.cmake"
          DESTINATION "${SDL_INSTALL_CMAKEDIR}")

  # ---------------------------------------------------------------- sdl2.pc and sdl2-config
  #
  # ⚠ THE PREFIX IS RELATIVE TO THE .pc FILE, NOT ABSOLUTE, and that is not a stylistic choice. This
  # prefix is installed once and then MOVED: release/make-sdk-bundle.sh stages it into a tarball that
  # a consumer unpacks wherever they like, the same way toolchain/orbis-sdk.cmake resolves its four
  # paths from CMAKE_CURRENT_LIST_DIR rather than baking them in. An absolute prefix= would point at
  # the machine that cut the bundle. ${pcfiledir} is pkg-config >= 0.29 and every pkgconf; the CMake
  # half is relocatable already, through @PACKAGE_INIT@ above and _IMPORT_PREFIX in the targets file.
  # The cost is that --cflags prints .../lib/pkgconfig/../../include, which resolves correctly and
  # reads oddly.
  set(prefix "\${pcfiledir}/../..")
  set(exec_prefix "\${prefix}")
  set(libdir "\${exec_prefix}/${CMAKE_INSTALL_LIBDIR}")
  set(includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
  # sdl2-config computes its own prefix from where the script sits; this is the hop from bin/ to it.
  file(RELATIVE_PATH bin_prefix_relpath
       "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}" "${CMAKE_INSTALL_PREFIX}")

  # Static only, no shared library on this platform: BUILD_SHARED_LIBS is forced OFF by the toolchain
  # file and nothing is dlopen()ed into a fake-signed eboot. The four markers are how upstream's
  # sdl2-config.in comments out the arms that do not apply.
  set(ENABLE_STATIC_TRUE  "")
  set(ENABLE_STATIC_FALSE "#")
  set(ENABLE_SHARED_TRUE  "#")
  set(ENABLE_SHARED_FALSE "")
  set(PKGCONFIG_LIBS_PRIV "")
  set(PKGCONFIG_DEPENDS   "")
  set(SDL_RLD_FLAGS       "")
  set(SDL_LIBS            "-lSDL2")
  string(REPLACE ";" " " SDL_STATIC_LIBS "${SDL_ORBIS_SCE_LIBS}")
  set(SDL_CFLAGS "-DSDL_ORBIS_ENABLE_AUDIO=${SDL_ORBIS_ENABLE_AUDIO} \
-DSDL_ORBIS_ENABLE_JOYSTICK=${SDL_ORBIS_ENABLE_JOYSTICK} \
-DSDL_ORBIS_ENABLE_VIDEO=${SDL_ORBIS_ENABLE_VIDEO}")

  configure_file("${SDL_DIR}/sdl2.pc.in"      "${CMAKE_CURRENT_BINARY_DIR}/sdl2.pc"      @ONLY)
  configure_file("${SDL_DIR}/sdl2-config.in"  "${CMAKE_CURRENT_BINARY_DIR}/sdl2-config"  @ONLY)
  install(FILES    "${CMAKE_CURRENT_BINARY_DIR}/sdl2.pc"
          DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
  install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/sdl2-config"
          DESTINATION "${CMAKE_INSTALL_BINDIR}")

  # The licence travels with the binary, because the binary is what gets redistributed - the same
  # rule the SDK bundle's own ledger follows.
  install(FILES "${SDL_DIR}/LICENSE.txt"
          DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/SDL2")

  message(STATUS "SDL2/orbis: portlib package ${SDL_VERSION} -> ${CMAKE_INSTALL_PREFIX}")
endif()
