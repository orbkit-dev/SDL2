#!/usr/bin/env bash
# Build libSDL2.a, install the portlib into a scratch prefix, and build a stranger's project against
# it - out of a copy of package-consumer/ that sits outside this checkout, so nothing it compiles can
# reach these sources.
#
#   ORBIS_KIT_DIR=<kit> OO_PS4_TOOLCHAIN=<sdk> ORBIS_COMPAT_DIR=<overlay> \
#     ORBIS_MESA_SRC=<mesa-ps4> orbis/test/run-package-test.sh
#
# Optional: WORKDIR=<dir> to keep the artefacts, ORBIS_MESA_BUILD=<dir> if it is not <mesa>/build-orbis.
#
# ⚠ THE PREFIX HOLDS TWO PORTLIBS NOW, SDL2 AND OrbisMesa, SINCE 2026-09-20. That is not the test
# reaching for extra help: it is what a portlibs prefix holds in every real regime (a bundle's
# portlibs/ carries both), and with SDL_ORBIS_VIDEO=ON there is no such thing as an SDL2 consumer that
# does not need Mesa's archive group - SDL_video.c's bootstrap array names ORBIS_bootstrap and reaching
# SDL_strlcpy reaches it. What matters is that the CONSUMER still sees only the prefix: no
# ORBIS_MESA_BUILD is passed to it any more, and its CMakeLists.txt names no archive and no Mesa
# variable at all. Step 6 is the other half of the claim - a prefix with SDL2 and NO Mesa, where
# find_package(SDL2) must refuse with a diagnosis instead of handing out a package nothing can link.
#
# ⚠ WHAT EACH STEP IS FOR, because a test that can see the source tree proves nothing:
#   1. build + install SDL2, and install the OrbisMesa portlib, into a prefix that contains nothing else
#   2. grep the installed package for this checkout's path - an exported -I into the sources is the
#      failure mode generator expressions exist to prevent, and it is invisible at build time when
#      the sources are still there
#   3. configure and build the consumer from a COPY, with only -DORBIS_PORTLIBS_DIR pointing at the
#      prefix. Its main.c is an #error unless the three SDL_ORBIS_ENABLE_* switches arrive, and it
#      cannot link at all unless OrbisMesa::GL reached it through SDL2's own package.
#   4. read sdl2.pc back through pkg-config with PKG_CONFIG_LIBDIR set to the prefix, and assert the
#      three switches are in --cflags and libSDL2.a in --libs
#   5. sdl2-config
#   6. the refusal: the same consumer against a prefix with no Mesa in it
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
ORBIS="$(cd "$HERE/.." && pwd -P)"
SDLSRC="$(cd "$ORBIS/.." && pwd -P)"

: "${ORBIS_KIT_DIR:?set ORBIS_KIT_DIR to an orbis-porting-kit checkout}"
TOOLCHAIN="$ORBIS_KIT_DIR/cmake/ps4-openorbis.cmake"
[ -f "$TOOLCHAIN" ] || { echo "no toolchain file at $TOOLCHAIN" >&2; exit 1; }

# mesa-ps4, for its portlib project. Absent, the test still runs: it skips installing OrbisMesa and
# expects the refusal everywhere, which is a weaker but honest result rather than a silent pass.
MESASRC="${ORBIS_MESA_SRC:-}"
MESAPORTLIB=""
if [ -n "$MESASRC" ] && [ -f "$MESASRC/build-support/orbis/portlib/CMakeLists.txt" ]; then
  MESAPORTLIB="$MESASRC/build-support/orbis/portlib"
fi

WORKDIR="${WORKDIR:-$(mktemp -d)}"
mkdir -p "$WORKDIR"
PREFIX="$WORKDIR/prefix"
fail=0
say(){ printf '== %s\n' "$*"; }
bad(){ printf '!! %s\n' "$*" >&2; fail=1; }

say "1. build and install into $PREFIX"
# ⚠ THE MESA PORTLIB GOES IN FIRST, because SDL2's own configure now asks find_package(OrbisMesa) for
# the EGL headers the library is compiled against - the same headers the installed libEGL.a was built
# from, which is a stronger guarantee than a path to some checkout's include/.
if [ -n "$MESAPORTLIB" ]; then
  cmake -S "$MESAPORTLIB" -B "$WORKDIR/build-mesa" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        ${ORBIS_MESA_BUILD:+-DORBIS_MESA_BUILD="$ORBIS_MESA_BUILD"} \
        >"$WORKDIR/mesa-configure.log" 2>&1 \
    || { tail -20 "$WORKDIR/mesa-configure.log" >&2; echo "configure of the OrbisMesa portlib failed" >&2; exit 1; }
  cmake --install "$WORKDIR/build-mesa" >"$WORKDIR/mesa-install.log" 2>&1 \
    || { tail -20 "$WORKDIR/mesa-install.log" >&2; echo "install of the OrbisMesa portlib failed" >&2; exit 1; }
  echo "   OrbisMesa portlib installed from $MESAPORTLIB"
else
  echo "   no mesa-ps4 portlib project (set ORBIS_MESA_SRC) - the consumer is expected to be refused"
fi
cmake -S "$ORBIS" -B "$WORKDIR/build" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
      -DORBIS_PORTLIBS_DIR="$PREFIX" \
      -DCMAKE_INSTALL_PREFIX="$PREFIX" >"$WORKDIR/configure.log" 2>&1 \
  || { tail -20 "$WORKDIR/configure.log" >&2; echo "configure of orbis/ failed" >&2; exit 1; }
cmake --build "$WORKDIR/build" -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)" \
      >"$WORKDIR/build.log" 2>&1 \
  || { tail -20 "$WORKDIR/build.log" >&2; echo "build of libSDL2.a failed" >&2; exit 1; }
cmake --install "$WORKDIR/build" >"$WORKDIR/install.log" 2>&1 \
  || { tail -20 "$WORKDIR/install.log" >&2; echo "install failed" >&2; exit 1; }

for f in lib/libSDL2.a lib/cmake/SDL2/SDL2Config.cmake lib/cmake/SDL2/SDL2ConfigVersion.cmake \
         lib/cmake/SDL2/SDL2staticTargets.cmake lib/pkgconfig/sdl2.pc bin/sdl2-config \
         include/SDL2/SDL.h include/SDL2/SDL_config_orbis.h; do
  [ -e "$PREFIX/$f" ] || bad "the package is missing $f"
done

say "2. the installed package must not mention $SDLSRC"
# ⚠ THE PACKAGE FILES, NOT THE WHOLE PREFIX. Since OrbisMesa moved in, the prefix also holds 84 MB of
# Mesa archives whose debug info and __FILE__ strings legitimately name Mesa's own build directory -
# but never this checkout, so the search is unchanged in what it looks for and merely no longer walks
# them: it is the text files that have to resolve from their own location.
if grep -rl --binary-files=without-match "$SDLSRC" "$PREFIX/lib/cmake" "$PREFIX/lib/pkgconfig" \
        "$PREFIX/bin" "$PREFIX/include" 2>/dev/null | grep -q .; then
  grep -rn --binary-files=without-match "$SDLSRC" "$PREFIX/lib/cmake" "$PREFIX/lib/pkgconfig" \
       "$PREFIX/bin" "$PREFIX/include" 2>/dev/null | head -5 >&2
  bad "the installed package points back into the checkout: a consumer would compile THOSE headers"
fi

say "3. build the consumer from a copy outside the checkout"
CONSUMER="$WORKDIR/stranger"
rm -rf "$CONSUMER"; mkdir -p "$CONSUMER"
cp "$HERE/package-consumer/CMakeLists.txt" "$HERE/package-consumer/main.c" "$CONSUMER/"
# ⚠ NO -DORBIS_MESA_BUILD, AND THAT ABSENCE IS THE POINT OF TODAY'S WORK. Until 2026-09-20 this line
# passed the Mesa build tree to a consumer that then wrote out a thirteen-item archive group by hand.
# The only thing it is told now is where the portlibs prefix is - the same one variable a stranger's
# build gets from the toolchain file without being told anything at all.
# ⚠ WITHOUT THE MESA PORTLIB THE REFUSAL IS THIS STEP'S PASS, AND SAYING SO IS THE FIX. Step 1
# already prints "the consumer is expected to be refused" when ORBIS_MESA_SRC is unset; this block
# then called bad() on exactly that refusal and the whole run ended FAIL - a script announcing an
# expectation and then failing when it came true. MEASURED 2026-09-20 with ORBIS_MESA_SRC removed
# from the environment: "!! find_package(SDL2) failed" and three "was not produced", on a package
# that is correct. A test that cannot tell its expected outcome from a defect teaches nobody
# anything, and this one is the gate on a portlib a stranger is meant to rely on.
if cmake -S "$CONSUMER" -B "$WORKDIR/consumer-build" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
      -DORBIS_PORTLIBS_DIR="$PREFIX" \
      >"$WORKDIR/consumer-configure.log" 2>&1; then
  consumer_configured=yes
else
  consumer_configured=no
fi
grep -E "^-- consumer:" "$WORKDIR/consumer-configure.log" || true
if [ -z "$MESAPORTLIB" ]; then
  # The GL stack is genuinely absent, so a refusal is correct and a success would be the bug.
  if [ "$consumer_configured" = yes ]; then
    bad "find_package(SDL2) succeeded with no Mesa in the prefix - the refusal is missing"
  else
    grep -qE 'OrbisMesa|SDL_ORBIS_VIDEO=OFF' "$WORKDIR/consumer-configure.log" \
      && echo "   refused, and the message names the portlib and the opt-out - as intended" \
      || bad "refused, but the message explains nothing: $(tail -1 "$WORKDIR/consumer-configure.log")"
  fi
  echo "   no GL stack in this prefix; steps that need a linked consumer are skipped"
else
  [ "$consumer_configured" = yes ] \
    || { tail -30 "$WORKDIR/consumer-configure.log" >&2; bad "find_package(SDL2) failed"; }
  cmake --build "$WORKDIR/consumer-build" >"$WORKDIR/consumer-build.log" 2>&1 \
    || { tail -30 "$WORKDIR/consumer-build.log" >&2; bad "the consumer did not compile and link"; }
  for exe in consumer_alias consumer_static consumer_vars; do
    [ -f "$WORKDIR/consumer-build/$exe" ] || bad "$exe was not produced"
  done
fi
if [ -n "$MESAPORTLIB" ]; then
  # ⚠ THE GL STACK MUST HAVE ARRIVED THROUGH SDL2'S PACKAGE, and the consumer's CMakeLists.txt is where
  # that is proved by absence - it contains no find_package(OrbisMesa) and no archive. Asserting the
  # target exists is asserting SDL2Config.cmake went and found it.
  grep -q "OrbisMesa came through SDL2's own package" "$WORKDIR/consumer-configure.log" \
    || bad "OrbisMesa::GL did not reach the consumer through SDL2's package"
  L="$WORKDIR/consumer-build/CMakeFiles/consumer_static.dir/link.txt"
  if [ -f "$L" ]; then
    for want in -- '--start-group' '--whole-archive' "$PREFIX/lib/libEGL.a" "$PREFIX/lib/libvulkan_radeon.a"; do
      [ "$want" = "--" ] && continue
      grep -q -- "$want" "$L" || bad "the consumer's link line has no $want - SDL2 did not pass the group on"
    done
    # The archives must come out of the PREFIX, not out of Mesa's build tree. A package that named the
    # build tree would link the right bytes for the wrong reason and break on anyone else's machine.
    if [ -n "${ORBIS_MESA_BUILD:-}" ] && grep -q -- "$ORBIS_MESA_BUILD/" "$L"; then
      bad "the consumer's link line names $ORBIS_MESA_BUILD - the package leaked the build tree"
    fi
  else
    bad "no $L to read the group back from"
  fi
fi

say "4. pkg-config, with PKG_CONFIG_LIBDIR pointed at the prefix"
# ⚠ AND THE SAME EXPECTED FAILURE ONE STEP LOWER. sdl2.pc carries `Requires.private: orbis-mesa-gl`,
# so with no Mesa in the prefix pkg-config correctly refuses - "Package 'orbis-mesa-gl', required by
# 'sdl2', not found" - and under `set -e` that ended the whole run with no verdict printed at all.
# MEASURED 2026-09-20: the script stopped inside step 4 and neither PASS nor FAIL was reached, which
# is worse than a red result because nothing says what happened.
if command -v pkg-config >/dev/null && [ -z "$MESAPORTLIB" ]; then
  if PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" pkg-config --exists sdl2 2>/dev/null; then
    bad "sdl2.pc resolves with no Mesa in the prefix - Requires.private is missing"
  else
    # ⚠ READ THE DIAGNOSIS OUT OF THE FILE, NOT OUT OF pkg-config's EXIT PATH. Which stream and
    # which wording pkg-config uses for a missing Requires.private differs between pkg-config and
    # pkgconf and between versions, so asserting on its message tests the tool rather than our
    # package. MEASURED 2026-09-20: --print-errors --libs printed nothing that contained the name,
    # and the check reported a defect in a .pc file that is correct. What must be true is that
    # sdl2.pc declares the requirement at all.
    _pc="$PREFIX/lib/pkgconfig/sdl2.pc"
    grep -qE '^Requires(\.private)?:.*orbis-mesa-gl' "$_pc" \
      && echo "   refused, and sdl2.pc names orbis-mesa-gl as the requirement - as intended" \
      || bad "sdl2.pc does not declare orbis-mesa-gl: $(grep -E '^Requires' "$_pc" || echo 'no Requires line at all')"
  fi
elif command -v pkg-config >/dev/null; then
  pc_cflags="$(PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" pkg-config --cflags sdl2)"
  pc_libs="$(PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" pkg-config --libs sdl2)"
  printf '   --cflags: %s\n   --libs:   %s\n' "$pc_cflags" "$pc_libs"
  for d in SDL_ORBIS_ENABLE_AUDIO SDL_ORBIS_ENABLE_JOYSTICK SDL_ORBIS_ENABLE_VIDEO; do
    case "$pc_cflags" in *"-D$d="*) ;; *) bad "sdl2.pc Cflags has no -D$d" ;; esac
  done
  case "$pc_cflags" in *"$PREFIX"*) ;; *) bad "sdl2.pc Cflags does not resolve into $PREFIX" ;; esac
  case "$pc_libs"   in *"$PREFIX"*) ;; *) bad "sdl2.pc Libs does not resolve into $PREFIX" ;; esac
  # ⚠ PLAIN --libs MUST CARRY THE GL STACK, and asserting it is the only way this class of defect is
  # visible from here. There is no shared libSDL2, so every consumer is a static consumer - but most
  # will never pass --static, because on every other platform they do not have to. With
  # Requires.private the group appeared only under --static, and an autotools or meson build
  # configured clean and died with about thirty undefined egl* at link, which no check here saw.
  case "$pc_libs" in
    *libvulkan_radeon.a*|*orbis-mesa*|*libEGL.a*) ;;
    *) bad "pkg-config --libs sdl2 carries no Mesa archive group: $pc_libs" ;;
  esac
else
  echo "   pkg-config absent; skipped"
fi

say "5. sdl2-config, the autotools-era entry point some build systems still call"
sc_cflags="$("$PREFIX/bin/sdl2-config" --cflags)"
sc_libs="$("$PREFIX/bin/sdl2-config" --static-libs)"
printf '   --cflags:      %s\n   --static-libs: %s\n' "$sc_cflags" "$sc_libs"
# ⚠ COMPARE RESOLVED PATHS, NOT THE STRINGS. sdl2-config answers with `dirname $0` walked up, so
# on macOS it reports /private/var/folders/... where mktemp handed this script /var/folders/... - the
# two are the same directory through a system symlink (/var -> /private/var). Compared as strings the
# check failed on a package that is entirely correct, which is the same class of mistake as taking
# ${OO_PS4_TOOLCHAIN}/.. through a symlinked SDK directory.
_resolve(){ ( cd "$1" 2>/dev/null && pwd -P ) || printf '%s' "$1"; }
[ "$(_resolve "$("$PREFIX/bin/sdl2-config" --prefix)")" = "$(_resolve "$PREFIX")" ] \
  || bad "sdl2-config --prefix is $("$PREFIX/bin/sdl2-config" --prefix), not $PREFIX"
for d in SDL_ORBIS_ENABLE_AUDIO SDL_ORBIS_ENABLE_JOYSTICK SDL_ORBIS_ENABLE_VIDEO; do
  case "$sc_cflags" in *"-D$d="*) ;; *) bad "sdl2-config --cflags has no -D$d" ;; esac
done
case "$sc_libs" in *"$PREFIX/lib/libSDL2.a"*) ;; *) bad "sdl2-config --static-libs does not name the archive" ;; esac
case "$sc_libs" in *-lScePad*) ;; *) bad "sdl2-config --static-libs does not carry the Sce import stubs" ;; esac

say "6. the refusal: a prefix with SDL2 and no Mesa in it"
# ⚠ THE FALLBACK THE OLD CONSUMER'S FATAL_ERROR USED TO BE, MOVED INTO THE PACKAGE AND MEASURED HERE.
# With SDL_ORBIS_VIDEO=ON, an SDL2 package without Mesa's archive group is a package nothing can link
# against: SDL_video.c's bootstrap array names ORBIS_bootstrap and reaching SDL_strlcpy reaches it, so
# the consumer would configure clean and die on ~30 undefined egl* symbols in a project that never
# mentioned EGL. The package must refuse instead, and it must say what is missing. The way to fail this
# check is to "fix" a missing Mesa by relaxing the dependency, which is why it is a test and not a note.
BARE="$WORKDIR/prefix-no-mesa"
rm -rf "$BARE"
mkdir -p "$BARE"
# Everything SDL2 installed, and nothing OrbisMesa did. Built by copying the prefix and deleting Mesa's
# half rather than by a second SDL2 build, so that the SDL2 package under test is byte-for-byte the one
# step 3 just used.
( cd "$PREFIX" && tar cf - . ) | ( cd "$BARE" && tar xf - )
rm -rf "$BARE/lib/cmake/OrbisMesa" "$BARE/lib/pkgconfig/orbis-mesa-gl.pc" \
       "$BARE/lib/pkgconfig/orbis-mesa-vulkan.pc" "$BARE/lib/pkgconfig/egl.pc" \
       "$BARE/lib/pkgconfig/glesv2.pc" "$BARE/lib/pkgconfig/glesv1_cm.pc" \
       "$BARE"/lib/libEGL.a "$BARE"/lib/libGLES*.a "$BARE"/lib/libgallium-*.a \
       "$BARE"/lib/libvulkan_radeon.a "$BARE"/lib/libmesa_zlib.a
[ -f "$BARE/lib/cmake/SDL2/SDL2Config.cmake" ] || bad "the no-Mesa prefix lost SDL2's package too"
if cmake -S "$CONSUMER" -B "$WORKDIR/consumer-build-no-mesa" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
         -DORBIS_PORTLIBS_DIR="$BARE" >"$WORKDIR/consumer-no-mesa.log" 2>&1; then
  bad "find_package(SDL2) succeeded against a prefix with no Mesa - it must refuse with a diagnosis"
else
  for phrase in -- "orbis video driver" "ORBIS_bootstrap" "OrbisMesa portlib" "SDL_ORBIS_VIDEO=OFF" \
                "SDL2_ORBIS_NO_GL_STACK"; do
    [ "$phrase" = "--" ] && continue
    grep -q "$phrase" "$WORKDIR/consumer-no-mesa.log" \
      || bad "the refusal does not mention '$phrase' - it is a failure without a diagnosis"
  done
  echo "   refused, and the message names the cause and all three ways out"
fi
# And the opt-out for somebody who links Mesa's group by hand, the way RetroArch's Makefile.orbis does:
# the package must then configure, and the consumer must fail at the LINK rather than at find_package.
if cmake -S "$CONSUMER" -B "$WORKDIR/consumer-build-optout" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
         -DORBIS_PORTLIBS_DIR="$BARE" -DSDL2_ORBIS_NO_GL_STACK=ON \
         >"$WORKDIR/consumer-optout.log" 2>&1; then
  echo "   -DSDL2_ORBIS_NO_GL_STACK=ON configures, as documented in the refusal"
else
  tail -20 "$WORKDIR/consumer-optout.log" >&2
  bad "-DSDL2_ORBIS_NO_GL_STACK=ON did not configure, so the refusal names a way out that does not work"
fi

if [ "$fail" = 0 ]; then
  echo "== PASS ($WORKDIR)"
else
  echo "== FAIL ($WORKDIR)" >&2
fi
exit "$fail"
