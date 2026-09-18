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

target_include_directories(SDL2-static
  PUBLIC  "${SDL_DIR}/include"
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
target_compile_definitions(SDL2-static PUBLIC
  SDL_ORBIS_ENABLE_AUDIO=$<BOOL:${SDL_ORBIS_AUDIO}>
  SDL_ORBIS_ENABLE_JOYSTICK=$<BOOL:${SDL_ORBIS_JOYSTICK}>
  SDL_ORBIS_ENABLE_VIDEO=$<BOOL:${SDL_ORBIS_VIDEO}>)

# ⚠ SDL_dynapi.h has no command-line switch, but it honours "this platform needs dlopen and has
# none", which is exactly this target: there is no dynamic loading into a fake-signed eboot.
target_compile_definitions(SDL2-static PRIVATE DYNAPI_NEEDS_DLOPEN=1)

target_compile_options(SDL2-static PRIVATE -Wno-declaration-after-statement)

# ⚠ NAMED HERE, NOT LEFT TO THE CONSUMER: each driver is useless without its stub library, and a
# missing one surfaces as an undefined symbol at the final link of a title, far from the driver that
# needed it. INTERFACE so they travel to the executable's link line through this target.
if(SDL_ORBIS_AUDIO)
  target_link_libraries(SDL2-static INTERFACE -lSceAudioOut -lSceUserService)
endif()
if(SDL_ORBIS_JOYSTICK)
  target_link_libraries(SDL2-static INTERFACE -lScePad -lSceUserService)
endif()
if(SDL_ORBIS_VIDEO)
  # The GL stack itself (Mesa's libEGL.a, libgallium, RADV) is the title's link line, not SDL's:
  # it has to be one --start-group with --whole-archive on the ICD, which only the executable can
  # arrange. libSceVideoOut and libSceGnmDriver are what Mesa's wsi_orbis calls.
  target_link_libraries(SDL2-static INTERFACE -lSceVideoOut -lSceGnmDriver -lSceSystemService)
endif()
