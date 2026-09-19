#!/usr/bin/env bash
# Build libSDL2.a, install the portlib into a scratch prefix, and build a stranger's project against
# it - out of a copy of package-consumer/ that sits outside this checkout, so nothing it compiles can
# reach these sources.
#
#   ORBIS_KIT_DIR=<kit> OO_PS4_TOOLCHAIN=<sdk> ORBIS_COMPAT_DIR=<overlay> orbis/test/run-package-test.sh
#
# Optional: WORKDIR=<dir> to keep the artefacts, ORBIS_MESA_SRC=<mesa> for the EGL headers.
#
# ⚠ WHAT EACH STEP IS FOR, because a test that can see the source tree proves nothing:
#   1. build + install into a prefix that contains nothing else
#   2. grep the installed package for this checkout's path - an exported -I into the sources is the
#      failure mode generator expressions exist to prevent, and it is invisible at build time when
#      the sources are still there
#   3. configure and build the consumer from a COPY, with only -DORBIS_PORTLIBS_DIR pointing at the
#      prefix. Its main.c is an #error unless the three SDL_ORBIS_ENABLE_* switches arrive.
#   4. read sdl2.pc back through pkg-config with PKG_CONFIG_LIBDIR set to the prefix, and assert the
#      three switches are in --cflags and libSDL2.a in --libs
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
ORBIS="$(cd "$HERE/.." && pwd -P)"
SDLSRC="$(cd "$ORBIS/.." && pwd -P)"

: "${ORBIS_KIT_DIR:?set ORBIS_KIT_DIR to an orbis-porting-kit checkout}"
TOOLCHAIN="$ORBIS_KIT_DIR/cmake/ps4-openorbis.cmake"
[ -f "$TOOLCHAIN" ] || { echo "no toolchain file at $TOOLCHAIN" >&2; exit 1; }

WORKDIR="${WORKDIR:-$(mktemp -d)}"
mkdir -p "$WORKDIR"
PREFIX="$WORKDIR/prefix"
fail=0
say(){ printf '== %s\n' "$*"; }
bad(){ printf '!! %s\n' "$*" >&2; fail=1; }

say "1. build and install into $PREFIX"
cmake -S "$ORBIS" -B "$WORKDIR/build" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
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
if grep -rl --binary-files=without-match "$SDLSRC" "$PREFIX" 2>/dev/null | grep -q .; then
  grep -rn --binary-files=without-match "$SDLSRC" "$PREFIX" 2>/dev/null | head -5 >&2
  bad "the installed package points back into the checkout: a consumer would compile THOSE headers"
fi

say "3. build the consumer from a copy outside the checkout"
CONSUMER="$WORKDIR/stranger"
rm -rf "$CONSUMER"; mkdir -p "$CONSUMER"
cp "$HERE/package-consumer/CMakeLists.txt" "$HERE/package-consumer/main.c" "$CONSUMER/"
cmake -S "$CONSUMER" -B "$WORKDIR/consumer-build" -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
      -DORBIS_PORTLIBS_DIR="$PREFIX" -DORBIS_MESA_BUILD="${ORBIS_MESA_BUILD:-${ORBIS_MESA_SRC:-}/build-orbis}" \
      >"$WORKDIR/consumer-configure.log" 2>&1 \
  || { tail -30 "$WORKDIR/consumer-configure.log" >&2; bad "find_package(SDL2) failed"; }
grep -E "^-- consumer:" "$WORKDIR/consumer-configure.log" || true
cmake --build "$WORKDIR/consumer-build" >"$WORKDIR/consumer-build.log" 2>&1 \
  || { tail -30 "$WORKDIR/consumer-build.log" >&2; bad "the consumer did not compile and link"; }
for exe in consumer_alias consumer_static consumer_vars; do
  [ -f "$WORKDIR/consumer-build/$exe" ] || bad "$exe was not produced"
done

say "4. pkg-config, with PKG_CONFIG_LIBDIR pointed at the prefix"
if command -v pkg-config >/dev/null; then
  pc_cflags="$(PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" pkg-config --cflags sdl2)"
  pc_libs="$(PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" pkg-config --libs sdl2)"
  printf '   --cflags: %s\n   --libs:   %s\n' "$pc_cflags" "$pc_libs"
  for d in SDL_ORBIS_ENABLE_AUDIO SDL_ORBIS_ENABLE_JOYSTICK SDL_ORBIS_ENABLE_VIDEO; do
    case "$pc_cflags" in *"-D$d="*) ;; *) bad "sdl2.pc Cflags has no -D$d" ;; esac
  done
  case "$pc_cflags" in *"$PREFIX"*) ;; *) bad "sdl2.pc Cflags does not resolve into $PREFIX" ;; esac
  case "$pc_libs"   in *"$PREFIX"*) ;; *) bad "sdl2.pc Libs does not resolve into $PREFIX" ;; esac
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

if [ "$fail" = 0 ]; then
  echo "== PASS ($WORKDIR)"
else
  echo "== FAIL ($WORKDIR)" >&2
fi
exit "$fail"
