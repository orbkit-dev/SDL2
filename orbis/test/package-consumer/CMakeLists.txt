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

# ⚠ WITH SDL_ORBIS_VIDEO=ON EVERY EXECUTABLE NEEDS THE GL STACK, AND THE PACKAGE NOW CARRIES IT.
# Measured with lld's --why-extract, 2026-09-19: SDL_assert.c.obj references SDL_ExitProcess, which
# extracts SDL.c.obj, which references SDL_VideoInit, which extracts SDL_video.c.obj, whose bootstrap
# array names ORBIS_bootstrap - so calling ANY SDL function, even SDL_strlcpy, ends at ~30 undefined
# egl* symbols. They live in Mesa's libEGL.a, which only links as one --start-group with
# --whole-archive on the ICD.
#
# ⚠ AND THAT GROUP IS NOT IN THIS FILE ANY MORE, WHICH IS WHAT CHANGED ON 2026-09-20. It used to be
# here: thirteen items copied out of sonic3air's _ps4 CMakeLists, a glob of libgallium-*.a, a path into
# a Mesa build tree, and a FATAL_ERROR when ORBIS_MESA_BUILD was unset - all of it in the one file
# whose entire purpose is to contain nothing of the sort. The comment beside it said the group was
# something "only the executable can arrange", and the real reason was narrower: no PACKAGE supplied
# it. mesa-ps4's build-support/orbis/portlib now does, SDL2Config.cmake does find_package(OrbisMesa)
# and appends OrbisMesa::GL to SDL2::SDL2-static's link interface, and the three executables above
# link with Mesa named nowhere in this directory and no Mesa variable set on the command line.
#
# If the OrbisMesa package is absent from the prefix, the find_package(SDL2 REQUIRED) above refuses
# with SDL2's own diagnosis - what is missing, why it is needed, and the three ways out. That is the
# refusal that used to be here, moved to where the knowledge is; run-package-test.sh step 6 builds a
# prefix with SDL2 and no Mesa in it to check that it still fires.

message(STATUS "consumer: SDL2_VERSION=${SDL2_VERSION} SDL2_PREFIX=${SDL2_PREFIX}")
message(STATUS "consumer: SDL2_INCLUDE_DIRS=${SDL2_INCLUDE_DIRS}")
get_target_property(_defs SDL2::SDL2-static INTERFACE_COMPILE_DEFINITIONS)
get_target_property(_libs SDL2::SDL2-static INTERFACE_LINK_LIBRARIES)
get_target_property(_loc  SDL2::SDL2-static LOCATION)
message(STATUS "consumer: INTERFACE_COMPILE_DEFINITIONS=${_defs}")
message(STATUS "consumer: INTERFACE_LINK_LIBRARIES=${_libs}")
message(STATUS "consumer: archive=${_loc}")
# ⚠ PRINTED SO THE TEST CAN ASSERT IT CAME THROUGH SDL2, NOT THROUGH THIS FILE. Nothing here calls
# find_package(OrbisMesa); if this target exists it is because SDL2Config.cmake found it.
if(TARGET OrbisMesa::GL)
  get_target_property(_gl OrbisMesa::GL INTERFACE_LINK_LIBRARIES)
  message(STATUS "consumer: OrbisMesa came through SDL2's own package, version ${OrbisMesa_VERSION_STRING}")
  message(STATUS "consumer: OrbisMesa::GL=${_gl}")
else()
  message(STATUS "consumer: no OrbisMesa::GL target")
endif()
