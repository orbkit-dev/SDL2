# A stranger's project. Nothing here knows where SDL2 came from.
#
#   cmake -S orbis/test/package-consumer -B <build> \
#         -DCMAKE_TOOLCHAIN_FILE=$ORBIS_KIT_DIR/cmake/ps4-openorbis.cmake \
#         -DORBIS_PORTLIBS_DIR=<prefix>
#   cmake --build <build>
#
# ⚠ THE POINT IS WHAT IS ABSENT. There is no add_subdirectory, no path to the SDL2 checkout, no
# ${SDL_DIR}: if find_package() cannot find the installed package this does not configure, and if the
# package leaks a path into the source tree it is the source headers that get compiled and the test
# proves nothing. orbis/test/run-package-test.sh copies this directory somewhere else before building
# it for exactly that reason, and then greps the install tree for the checkout's path.

cmake_minimum_required(VERSION 3.16)
project(sdl2_package_consumer C)

find_package(SDL2 REQUIRED)

# Both spellings, because both are in use: Panda3DS's USE_SYSTEM_SDL2 arm links SDL2::SDL2
# (CMakeLists.txt:182-183), which upstream's SDL2Config.cmake defines as an alias of the static
# target, and a build that knows it wants the static one names SDL2::SDL2-static.
add_executable(consumer_alias  main.c)
target_link_libraries(consumer_alias  PRIVATE SDL2::SDL2)

add_executable(consumer_static main.c)
target_link_libraries(consumer_static PRIVATE SDL2::SDL2-static)

# The legacy variables upstream's config file also publishes; a 2013-era CMakeLists uses these.
add_executable(consumer_vars main.c)
target_include_directories(consumer_vars PRIVATE ${SDL2_INCLUDE_DIRS})
target_link_libraries(consumer_vars PRIVATE ${SDL2_LIBRARIES})

# ⚠ THE PACKAGE DOES NOT CARRY THE GL STACK, AND WITH SDL_ORBIS_VIDEO=ON EVERY EXECUTABLE NEEDS IT.
# Measured with lld's --why-extract, 2026-09-19: SDL_assert.c.obj references SDL_ExitProcess, which
# extracts SDL.c.obj, which references SDL_VideoInit, which extracts SDL_video.c.obj, whose bootstrap
# array names ORBIS_bootstrap - so calling ANY SDL function, even SDL_strlcpy, ends at ~30 undefined
# egl* symbols. They live in Mesa's libEGL.a, and Mesa has no package: its archives have to be one
# --start-group with --whole-archive on the ICD, which only the executable can arrange, so SDL's
# INTERFACE_LINK_LIBRARIES carries the six Sce import stubs and deliberately not this.
#
# The recipe below is sonic3air's (Oxygen/sonic3air/build/_ps4/CMakeLists.txt:311) and is here to
# prove the package links in the situation a real title is in - not to test Mesa. Without a Mesa
# build these three executables cannot link, and the test says so rather than passing quietly.
if(NOT ORBIS_MESA_BUILD AND DEFINED ENV{ORBIS_MESA_BUILD})
  set(ORBIS_MESA_BUILD "$ENV{ORBIS_MESA_BUILD}")
endif()
file(GLOB _mesa_gallium "${ORBIS_MESA_BUILD}/src/gallium/targets/dri/libgallium-*.a")
file(GLOB _mesa_zlib    "${ORBIS_MESA_BUILD}/subprojects/zlib-*/libz.a")
set(_mesa_radv "${ORBIS_MESA_BUILD}/src/amd/vulkan/libvulkan_radeon.a")
if(_mesa_gallium AND EXISTS "${_mesa_radv}" AND EXISTS "${ORBIS_MESA_BUILD}/src/egl/libEGL.a")
  set(_gl "SHELL:-Wl,--start-group ${ORBIS_MESA_BUILD}/src/egl/libEGL.a ${ORBIS_MESA_BUILD}/src/mesa/glapi/es2api/libGLESv2.a ${ORBIS_MESA_BUILD}/src/mesa/glapi/es1api/libGLESv1_CM.a ${_mesa_gallium} -Wl,--whole-archive ${_mesa_radv} -Wl,--no-whole-archive ${_mesa_zlib} -Wl,--end-group")
  foreach(_t consumer_alias consumer_static consumer_vars)
    target_link_options(${_t} PRIVATE "${_gl}" "SHELL:-Wl,--allow-multiple-definition")
  endforeach()
  message(STATUS "consumer: GL stack from ${ORBIS_MESA_BUILD}")
else()
  message(FATAL_ERROR
    "no Mesa archives under ORBIS_MESA_BUILD='${ORBIS_MESA_BUILD}' (libEGL.a, libGLESv2.a, "
    "libgallium-*.a, libvulkan_radeon.a). With SDL_ORBIS_VIDEO=ON nothing that calls an SDL "
    "function can link without them; pass -DORBIS_MESA_BUILD=<mesa build> or build with "
    "-DSDL_ORBIS_VIDEO=OFF.")
endif()

message(STATUS "consumer: SDL2_VERSION=${SDL2_VERSION} SDL2_PREFIX=${SDL2_PREFIX}")
message(STATUS "consumer: SDL2_INCLUDE_DIRS=${SDL2_INCLUDE_DIRS}")
get_target_property(_defs SDL2::SDL2-static INTERFACE_COMPILE_DEFINITIONS)
get_target_property(_libs SDL2::SDL2-static INTERFACE_LINK_LIBRARIES)
get_target_property(_loc  SDL2::SDL2-static LOCATION)
message(STATUS "consumer: INTERFACE_COMPILE_DEFINITIONS=${_defs}")
message(STATUS "consumer: INTERFACE_LINK_LIBRARIES=${_libs}")
message(STATUS "consumer: archive=${_loc}")
