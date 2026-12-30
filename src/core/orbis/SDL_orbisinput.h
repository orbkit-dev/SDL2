/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/

/* What the video drivers of both consoles (src/video/orbis, src/video/prospero) share: a USB keyboard and
 * mouse, the on-screen keyboard, and Vulkan on the headless surface that Mesa presents through the console's video output. */

#ifndef SDL_orbisinput_h_
#define SDL_orbisinput_h_

#include "../../video/SDL_sysvideo.h"

extern void ORBIS_InitInput(void);
extern void ORBIS_PumpInput(SDL_Window *window);

extern void ORBIS_InitScreenKeyboard(SDL_VideoDevice *device);
extern void ORBIS_PumpScreenKeyboard(SDL_Window *window);

extern void ORBIS_Vulkan_Init(SDL_VideoDevice *device);

#endif /* SDL_orbisinput_h_ */

/* vi: set ts=4 sw=4 expandtab: */
