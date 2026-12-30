# SDL2 for the PlayStation 4 (orbsdk) - libSDL2.a with the orbis video, joystick and
# audio drivers.
#
#   cmake -S <sdl2>/orbis -B build -DCMAKE_TOOLCHAIN_FILE=<orbsdk>/cmake/orbsdk.cmake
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
#   cmake --install build          # into orbsdk's portlibs prefix; <orbsdk>/tools/orbis-portlib.sh build sdl2
#   ... and in the other project:  find_package(SDL2 REQUIRED)
#                                  target_link_libraries(mygame PRIVATE SDL2::SDL2)
#
# ⚠ THIS EXISTS INSTEAD OF A PATCH TO SDL'S OWN CMakeLists.txt, AND THAT IS THE POINT OF THE FORK.
# Upstream's build keys every decision off CMAKE_SYSTEM_NAME, and this target is Generic with an
# x86_64-unknown-freebsd11 triple over musl headers - an arm that would be several hundred lines in a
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

if(NOT PS4 AND NOT PROSPERO)
  message(FATAL_ERROR
    "configure with -DCMAKE_TOOLCHAIN_FILE=<orbsdk>/cmake/orbsdk.cmake. This directory builds "
    "SDL2 for the console only; for a host build use SDL's own CMakeLists.txt one level up.")
endif()

get_filename_component(SDL_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

option(SDL_ORBIS_AUDIO    "build src/audio/orbis (sceAudioOut) instead of dummy audio only" ON)
option(SDL_ORBIS_JOYSTICK "build src/joystick/orbis (libScePad) instead of the dummy joystick" ON)
option(SDL_ORBIS_VIDEO    "build src/video/orbis (Mesa EGL) instead of dummy video only" ON)

# Mesa's include/ carries the EGL, GL, GLES2 and KHR headers the console's GL stack is built from.
# SDL vendors its own copies under src/video/khronos, which are enough to compile the driver, but a
# game links against Mesa - so where Mesa's headers are available they go first and the library is
# compiled against the same declarations it will be linked to.
#
# ⚠ THE PORTLIB IS ASKED BEFORE THE CHECKOUT, SINCE 2026-09-20. find_package(OrbisMesa) answers with
# the include/ tree that the installed libEGL.a was itself compiled from, which is a stronger claim
# than "whatever is in some mesa-ps4 checkout" - and it means that building libSDL2.a needs no Mesa
# variable either, just the portlibs prefix that cmake/orbsdk.cmake already resolves on its own.
# The PlayStation 5 has no Mesa yet: its video driver, src/video/prospero, is the CPU alone.
set(SDL_ORBIS_GL 0)
if(SDL_ORBIS_VIDEO AND NOT PROSPERO)
  set(SDL_ORBIS_GL 1)
endif()
if(NOT PROSPERO)
  find_package(OrbisMesa QUIET)
endif()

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
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/core/orbis/*.c)
endif()
if(SDL_ORBIS_VIDEO AND PROSPERO)
  list(APPEND SDL_SRC_GLOBS ${SDL_DIR}/src/video/prospero/*.c)
elseif(SDL_ORBIS_VIDEO)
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
# -I is searched ahead of every -isystem the toolchain file adds, including the SDK's include
# directory, which carries Piglet's own EGL and GLES2 headers - a different GL stack.
if(PROSPERO)
  message(STATUS "SDL2/orbis: PlayStation 5, no GL")
elseif(OrbisMesa_FOUND AND EXISTS "${OrbisMesa_INCLUDE_DIR}/EGL/egl.h")
  target_include_directories(SDL2-static BEFORE PRIVATE "${OrbisMesa_INCLUDE_DIR}")
  message(STATUS "SDL2/orbis: EGL headers from the OrbisMesa portlib, ${OrbisMesa_INCLUDE_DIR}")
elseif(ORBIS_MESA_SRC AND EXISTS "${ORBIS_MESA_SRC}/include/EGL/egl.h")
  target_include_directories(SDL2-static BEFORE PRIVATE "${ORBIS_MESA_SRC}/include")
  message(STATUS "SDL2/orbis: EGL headers from ${ORBIS_MESA_SRC}/include")
else()
  message(STATUS "SDL2/orbis: EGL headers from SDL's own src/video/khronos "
                 "(no OrbisMesa package and no ORBIS_MESA_SRC)")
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
  list(APPEND SDL_ORBIS_SCE_LIBS -lSceKeyboard -lSceMouse -lSceImeDialog -lSceCommonDialog -lSceSysmodule -lSceUserService)
endif()
if(SDL_ORBIS_VIDEO AND PROSPERO)
  list(APPEND SDL_ORBIS_SCE_LIBS -lSceVideoOut -lSceSystemService)
elseif(SDL_ORBIS_VIDEO)
  # ⚠ THE GL STACK ITSELF IS NO LONGER LEFT TO THE TITLE, SINCE 2026-09-20. It used to say here that
  # Mesa's archive group "has to be one --start-group with --whole-archive on the ICD, which only the
  # executable can arrange" - and the second half of that was simply wrong. An INTERFACE IMPORTED
  # target arranges it perfectly well; the group lands in <LINK_LIBRARIES> after the consumer's own
  # objects, which is where it belongs. What was true is that no PACKAGE supplied it, so the archives
  # could only come from a build-tree path a title wrote out by hand. OrbisMesa is that package now,
  # and the block at the bottom of this file makes SDL2's own package depend on it: a consumer gets
  # the GL stack from find_package(SDL2) and names no archive at all.
  #
  # These two stay here because they are SDL's own, not Mesa's: sceSystemServiceGetStatus and
  # sceSystemServiceReceiveEvent are called by src/video/orbis, and libSceVideoOut is called by both
  # SDL and Mesa's wsi_orbis. (OrbisMesa::GL carries -lSceVideoOut and -lSceGnmDriver itself, for the
  # 27 sceGnm*/sceVideoOut* symbols libvulkan_radeon.a imports; a stub named twice on a link line is
  # free, a stub named nowhere is an undefined symbol at the final link of a title.)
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
  # portlibs/lib64 on a Fedora runner - while cmake/orbsdk.cmake looks in portlibs/lib/pkgconfig for
  # the .pc either way, and the bundle stages one fixed layout. This prefix belongs to the target, and
  # the target's layout is not the host's business.
  set(CMAKE_INSTALL_LIBDIR "lib" CACHE PATH "the portlib prefix's layout is fixed; see the comment")
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)

  # The default install prefix is orbsdk's portlibs prefix, set by cmake/orbsdk.cmake (orbsdk
  # decision-17), so a cross-compiled archive never lands in the host's /usr/local.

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

  # ------------------------------------------------------------------ THE GL STACK, VIA OrbisMesa
  #
  # ⚠ THIS IS WHAT MAKES find_package(SDL2) ENOUGH, AND WHY IT IS AN APPENDED BLOCK RATHER THAN AN
  # EDIT TO UPSTREAM'S TEMPLATE. Measured with lld --why-extract, 2026-09-19: SDL_assert.c.obj
  # references SDL_ExitProcess, which extracts SDL.c.obj, which references SDL_VideoInit, which
  # extracts SDL_video.c.obj, whose bootstrap array names ORBIS_bootstrap - so calling ANY SDL
  # function, SDL_strlcpy included, ends at ~30 undefined egl* symbols. With SDL_ORBIS_VIDEO=ON there
  # is no such thing as a consumer that does not need Mesa. Until 2026-09-20 no package supplied it and
  # this one told the caller so; now mesa-ps4's build-support/orbis/portlib does, and SDL2's package
  # depends on it the way any package depends on another.
  #
  # The block is APPENDED to upstream's SDL2Config.cmake.in in the BUILD directory, and upstream's file
  # on disk is not touched. The reason is the one the header of this file gives for the whole fork:
  # every line this port adds to an upstream file is a line re-applied on every rebase onto a later
  # release-2.x tag, and these thirty would be the largest of them. The anchor is @PACKAGE_INIT@, which
  # every configure_package_config_file template has by definition - and if a future SDL2 drops it, the
  # check below refuses to configure rather than silently installing a package with no Mesa dependency
  # in it, which would link and then fail at a stranger's link line with no clue attached.
  file(READ "${SDL_DIR}/SDL2Config.cmake.in" _sdl_config_template)
  if(NOT _sdl_config_template MATCHES "@PACKAGE_INIT@")
    message(FATAL_ERROR
      "${SDL_DIR}/SDL2Config.cmake.in has no @PACKAGE_INIT@ in it, so it is not the "
      "configure_package_config_file template this port appends the OrbisMesa dependency to. Rebasing "
      "onto a tag that changed that file means re-reading the block below against the new one; it may "
      "not be dropped, because with SDL_ORBIS_VIDEO=ON every consumer of this package needs Mesa's "
      "archive group and nothing else in the package would say so.")
  endif()
  string(APPEND _sdl_config_template "
# ================================================================================================
# APPENDED BY SDL2/orbis/CMakeLists.txt - not upstream's. The PS4 GL stack.
#
# With the orbis video driver compiled in, SDL_video.c's bootstrap array names ORBIS_bootstrap, and
# reaching any SDL function at all reaches it: measured with lld --why-extract,
# SDL_assert.c.obj -> SDL.c.obj -> SDL_video.c.obj -> ~30 undefined egl* symbols. Those live in Mesa's
# libEGL.a, which only links as part of one --start-group with --whole-archive on the ICD. The
# OrbisMesa portlib package carries exactly that group on OrbisMesa::GL, so this is an ordinary
# package dependency and a consumer writes find_package(SDL2) and nothing else.
# ================================================================================================
set(SDL2_ORBIS_ENABLE_VIDEO @SDL_ORBIS_GL@)
option(SDL2_ORBIS_NO_GL_STACK
       \"do not require the OrbisMesa package; the consumer supplies Mesa's archive group itself\" OFF)
if(SDL2_ORBIS_ENABLE_VIDEO AND NOT SDL2_ORBIS_NO_GL_STACK)
  # ⚠ CMAKE_FIND_PACKAGE_NAME IS SAVED AND RESTORED BY HAND, which is the one thing find_dependency()
  # would have done for us. It is not used here because its failure message is generic - \"SDL2 could
  # not be found because dependency OrbisMesa could not be found\" - and the whole value of this block
  # is the diagnosis below, which names what is missing, why it is needed and the three ways out.
  set(_sdl2_orbis_saved_fpn \"\${CMAKE_FIND_PACKAGE_NAME}\")
  find_package(OrbisMesa QUIET)
  set(CMAKE_FIND_PACKAGE_NAME \"\${_sdl2_orbis_saved_fpn}\")
  unset(_sdl2_orbis_saved_fpn)

  if(OrbisMesa_FOUND)
    if(TARGET SDL2::SDL2-static)
      set_property(TARGET SDL2::SDL2-static APPEND PROPERTY INTERFACE_LINK_LIBRARIES \"-Wl,-u,eglInitialize\" OrbisMesa::GL)
    endif()
    if(TARGET SDL2::SDL2 AND NOT TARGET SDL2::SDL2-static)
      set_property(TARGET SDL2::SDL2 APPEND PROPERTY INTERFACE_LINK_LIBRARIES \"-Wl,-u,eglInitialize\" OrbisMesa::GL)
    endif()
    list(APPEND SDL2_STATIC_PRIVATE_LIBS \"-Wl,-u,eglInitialize\" OrbisMesa::GL)
  else()
    # ⚠ A REFUSAL WITH A DIAGNOSIS, NOT A LINK THAT FAILS LATER. Without this the consumer configures
    # cleanly and dies at its own link line on thirty undefined egl* symbols, in a project that never
    # mentioned EGL.
    set(SDL2_FOUND FALSE)
    set(SDL2_NOT_FOUND_MESSAGE
        \"this SDL2 was built with the orbis video driver (SDL_ORBIS_ENABLE_VIDEO=1), so every \"
        \"executable that calls any SDL function needs Mesa's EGL/GLES/gallium archive group - \"
        \"SDL_video.c's bootstrap array names ORBIS_bootstrap and reaching SDL_strlcpy reaches it. \"
        \"That group is supplied by the OrbisMesa portlib package, which is not installed in this \"
        \"prefix. Either install it into the same portlibs prefix:\\n\"
        \"    <orbsdk>/tools/orbis-portlib.sh build orbis-mesa\\n\"
        \"or build SDL2 with -DSDL_ORBIS_VIDEO=OFF, or - if you link Mesa's archive group yourself, \"
        \"the way RetroArch's Makefile.orbis does - configure with -DSDL2_ORBIS_NO_GL_STACK=ON.\")
  endif()
endif()
")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/SDL2Config.cmake.in" "${_sdl_config_template}")

  configure_package_config_file("${CMAKE_CURRENT_BINARY_DIR}/SDL2Config.cmake.in"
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
  # ⚠ THE pkg-config HALF OF THE SAME DEPENDENCY, and it has to be said separately because a
  # pkg-config consumer never reads the CMake package.
  #
  # ⚠ AND IT IS `Requires:`, NOT `Requires.private:`, BECAUSE THERE IS NO SHARED libSDL2 HERE. The
  # private form is right when a shared library resolves its own dependencies at load time, so a
  # consumer linking against it needs them only with --static. This target is a static archive and
  # nothing else exists: every consumer is a static consumer, and most of them will never pass
  # --static because on every other platform they do not have to. MEASURED 2026-09-20 with the
  # private form: `pkg-config --libs sdl2` printed -lSDL2 and the Sce stubs and NO archive group, and
  # `sdl2-config --static-libs` printed it without the group either - so an autotools or meson build
  # configured clean and died with about thirty undefined egl* at link. That is the same failure the
  # CMake side refuses outright, arriving at the one audience that cannot see the refusal.
  #
  # ⚠ AND IT MAKES sdl2.pc REFUSE RATHER THAN MISLEAD when the Mesa portlib is absent: pkg-config
  # reports "Package 'orbis-mesa-gl' required by 'sdl2' not found", which is the same diagnosis the
  # CMake side gives, in the same situation, to the other audience.
  if(SDL_ORBIS_GL)
    set(PKGCONFIG_DEPENDS "orbis-mesa-gl")
  else()
    set(PKGCONFIG_DEPENDS "")
  endif()
  set(SDL_RLD_FLAGS       "")
  set(SDL_LIBS            "-lSDL2")
  if(SDL_ORBIS_GL)
    # SDL names EGL weakly, and a weak name takes nothing out of an archive.
    string(APPEND SDL_LIBS " -Wl,-u,eglInitialize")
  endif()
  string(REPLACE ";" " " SDL_STATIC_LIBS "${SDL_ORBIS_SCE_LIBS}")
  set(SDL_CFLAGS "-DSDL_ORBIS_ENABLE_AUDIO=${SDL_ORBIS_ENABLE_AUDIO} \
-DSDL_ORBIS_ENABLE_JOYSTICK=${SDL_ORBIS_ENABLE_JOYSTICK} \
-DSDL_ORBIS_ENABLE_VIDEO=${SDL_ORBIS_ENABLE_VIDEO}")

  configure_file("${SDL_DIR}/sdl2.pc.in"      "${CMAKE_CURRENT_BINARY_DIR}/sdl2.pc"      @ONLY)
  # ⚠ REWRITTEN AFTER CONFIGURING RATHER THAN BY EDITING sdl2.pc.in, which is upstream's file. One
  # line of divergence in a template we would have to re-merge on every tag buys nothing over a
  # substitution here, and this fork's whole argument is that its upstream diff stays small enough to
  # rebase. The line is asserted rather than assumed: if upstream ever renames the field, this fails
  # loudly at configure time instead of shipping a .pc that silently drops the GL stack again.
  if(SDL_ORBIS_GL)
    file(READ "${CMAKE_CURRENT_BINARY_DIR}/sdl2.pc" _sdl_pc)
    if(NOT _sdl_pc MATCHES "Requires\\.private:[ \t]*orbis-mesa-gl")
      message(FATAL_ERROR
        "SDL2/orbis: sdl2.pc has no 'Requires.private: orbis-mesa-gl' line to promote. "
        "upstream's sdl2.pc.in changed shape; fix this block rather than shipping a .pc "
        "whose --libs omits the Mesa archive group.")
    endif()
    string(REGEX REPLACE "Requires\\.private:[ \t]*orbis-mesa-gl" "Requires: orbis-mesa-gl"
           _sdl_pc "${_sdl_pc}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sdl2.pc" "${_sdl_pc}")
    unset(_sdl_pc)
  endif()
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
