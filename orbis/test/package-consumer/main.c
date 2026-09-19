/*
 * The falsifier for the SDL2 portlib package.
 *
 * This translation unit is a CONSUMER's, not SDL's: it is compiled with whatever find_package(SDL2)
 * or `pkg-config --cflags sdl2` handed it, out of a project that cannot see the SDL2 checkout. If
 * the three switches do not travel with the package, the #errors below fire; if they travel but the
 * headers do not, the second block fires; and if the archive or its Sce import stubs are missing
 * from the package's link interface, this fails to link instead.
 *
 * ⚠ THE FAILURE THIS EXISTS TO CATCH IS SILENT WITHOUT IT. SDL_config_orbis.h is gated on
 * SDL_ORBIS_ENABLE_{AUDIO,JOYSTICK,VIDEO}. A consumer that gets the headers but not the defines
 * compiles a different SDL than the one inside libSDL2.a - different declarations, different struct
 * layouts - and both halves compile and link without a single diagnostic.
 */

#include <SDL.h>

#if !defined(SDL_ORBIS_ENABLE_AUDIO) || !defined(SDL_ORBIS_ENABLE_JOYSTICK) || !defined(SDL_ORBIS_ENABLE_VIDEO)
#error "the package did not deliver SDL_ORBIS_ENABLE_{AUDIO,JOYSTICK,VIDEO}. They must be in the exported target's INTERFACE_COMPILE_DEFINITIONS and in sdl2.pc's Cflags; without them this TU sees a different SDL than libSDL2.a is."
#endif

/* The switches arrived. Now prove they reached the configuration they gate - i.e. that SDL_config.h
 * really took its __ORBIS__ arm and that SDL_config_orbis.h read them - rather than being three
 * defines that landed somewhere harmless. */
#if SDL_ORBIS_ENABLE_AUDIO && !defined(SDL_AUDIO_DRIVER_ORBIS)
#error "SDL_ORBIS_ENABLE_AUDIO=1 but SDL_AUDIO_DRIVER_ORBIS is undefined: this is not the orbis SDL_config."
#endif
#if SDL_ORBIS_ENABLE_JOYSTICK && !defined(SDL_JOYSTICK_ORBIS)
#error "SDL_ORBIS_ENABLE_JOYSTICK=1 but SDL_JOYSTICK_ORBIS is undefined: this is not the orbis SDL_config."
#endif
#if SDL_ORBIS_ENABLE_VIDEO && !defined(SDL_VIDEO_DRIVER_ORBIS)
#error "SDL_ORBIS_ENABLE_VIDEO=1 but SDL_VIDEO_DRIVER_ORBIS is undefined: this is not the orbis SDL_config."
#endif

/* And that the platform header agrees this is the console, which is what selects all of the above. */
#ifndef __ORBIS__
#error "__ORBIS__ is not defined: this was not compiled with the PS4 toolchain file."
#endif

int main(int argc, char *argv[])
{
    SDL_version v;
    (void)argc;
    (void)argv;

    /* ⚠ WHAT THIS LINK PROVES, AND WHAT IT CANNOT. It proves the part the package owns: that
     * libSDL2.a is where the exported target says it is, that the headers came out of the prefix,
     * and that the six Sce import stubs travel in INTERFACE_LINK_LIBRARIES - a missing one appears
     * here as an undefined sce* symbol. It does not prove the GL stack, which the package does not
     * carry and which CMakeLists.txt adds separately.
     *
     * Leaf calls rather than SDL_Init() because this executable is never run: there is no console in
     * a package test, and SDL_Init would only fail later on a machine that is not a PS4. The archive
     * is one connected component either way - measured with lld --why-extract, SDL_strlcpy is enough
     * to extract SDL.c.obj and with it the whole video driver. */
    SDL_GetVersion(&v);
    (void)SDL_GetTicks();
    (void)SDL_GetError();
    return v.major == SDL_MAJOR_VERSION ? 0 : 1;
}
