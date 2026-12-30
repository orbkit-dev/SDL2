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
#include "../../SDL_internal.h"

#if defined(SDL_VIDEO_DRIVER_ORBIS) || defined(SDL_VIDEO_DRIVER_PROSPERO)

/* Vulkan has no loader here. The program links one with the driver (orbsdk's vkloader), and the reference is weak
 * so that a program without Vulkan still links. */

#include "SDL_orbisinput.h"

/* Vulkan's header and SDL_vulkan_internal.h define the same names when SDL_VIDEO_VULKAN is off, so what is needed of
 * the header is here. */
#define ORBIS_VK_HEADLESS_SURFACE_CREATE_INFO 1000256000
typedef struct
{
    int type;
    const void *next;
    Uint32 flags;
} ORBIS_VkHeadlessSurfaceCreateInfo;
typedef int (*ORBIS_vkCreateHeadlessSurface)(VkInstance instance, const ORBIS_VkHeadlessSurfaceCreateInfo *info,
                                             const void *allocator, VkSurfaceKHR *surface);

extern void *vkGetInstanceProcAddr(VkInstance instance, const char *name) __attribute__((weak));

static const char *const orbis_vulkan_extensions[] = { "VK_KHR_surface", "VK_EXT_headless_surface" };

static int ORBIS_Vulkan_LoadLibrary(_THIS, const char *path)
{
    if (!vkGetInstanceProcAddr) {
        return SDL_SetError("This program is linked without a Vulkan driver");
    }
    _this->vulkan_config.vkGetInstanceProcAddr = (void *)vkGetInstanceProcAddr;
    return 0;
}

static void ORBIS_Vulkan_UnloadLibrary(_THIS)
{
    _this->vulkan_config.vkGetInstanceProcAddr = NULL;
}

static SDL_bool ORBIS_Vulkan_GetInstanceExtensions(_THIS, SDL_Window *window, unsigned *count, const char **names)
{
    const unsigned available = SDL_arraysize(orbis_vulkan_extensions);
    unsigned i;

    if (names) {
        if (*count < available) {
            SDL_SetError("Output array for SDL_Vulkan_GetInstanceExtensions needs to be at least %u big", available);
            return SDL_FALSE;
        }
        for (i = 0; i < available; ++i) {
            names[i] = orbis_vulkan_extensions[i];
        }
    }
    *count = available;
    return SDL_TRUE;
}

static SDL_bool ORBIS_Vulkan_CreateSurface(_THIS, SDL_Window *window, VkInstance instance, VkSurfaceKHR *surface)
{
    ORBIS_VkHeadlessSurfaceCreateInfo info;
    ORBIS_vkCreateHeadlessSurface create = NULL;
    int result;

    if (vkGetInstanceProcAddr) {
        create = (ORBIS_vkCreateHeadlessSurface)vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT");
    }
    if (!create) {
        SDL_SetError("VK_EXT_headless_surface is not enabled in the Vulkan instance");
        return SDL_FALSE;
    }
    SDL_zero(info);
    info.type = ORBIS_VK_HEADLESS_SURFACE_CREATE_INFO;
    result = create(instance, &info, NULL, surface);
    if (result != 0) {
        SDL_SetError("vkCreateHeadlessSurfaceEXT failed: %d", result);
        return SDL_FALSE;
    }
    return SDL_TRUE;
}

void ORBIS_Vulkan_Init(SDL_VideoDevice *device)
{
    device->Vulkan_LoadLibrary = ORBIS_Vulkan_LoadLibrary;
    device->Vulkan_UnloadLibrary = ORBIS_Vulkan_UnloadLibrary;
    device->Vulkan_GetInstanceExtensions = ORBIS_Vulkan_GetInstanceExtensions;
    device->Vulkan_CreateSurface = ORBIS_Vulkan_CreateSurface;
}

#endif /* SDL_VIDEO_DRIVER_ORBIS || SDL_VIDEO_DRIVER_PROSPERO */

/* vi: set ts=4 sw=4 expandtab: */
