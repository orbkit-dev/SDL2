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

#ifdef SDL_VIDEO_DRIVER_PROSPERO

/* The PlayStation 5's screen: one full-screen window. The CPU writes its framebuffer, or the program draws in it with
 * Vulkan or OpenGL. The calls and the pixel layout are measured; orbsdk
 * doc-35 has them. */

#include "SDL_timer.h"
#include "../SDL_sysvideo.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"
#include "../../events/SDL_windowevents_c.h"
#include "../../core/orbis/SDL_orbisgl.h"
#include "../../core/orbis/SDL_orbisinput.h"

#include <emmintrin.h>
#include <stdarg.h>

#include <prospero/libkernel.h>
#include <prospero/libSceSystemService.h>
#include <prospero/libSceVideoOut.h>

#include <orbis_log.h>

#define PROSPERO_SCREEN_WIDTH  1920
#define PROSPERO_SCREEN_HEIGHT 1080
#define PROSPERO_REFRESH_RATE  60
#define PROSPERO_BUFFERS       2

#define PROSPERO_USER_SYSTEM     0xff
#define PROSPERO_FORMAT_BGRA     0x8000000000000000ull
#define PROSPERO_FLIP_VSYNC      1
#define PROSPERO_MEMORY_DISPLAY  0xc  /* not cached: what stays in a cache is not on the screen */
#define PROSPERO_PROT_CPU_GPU_RW 0x33
#define PROSPERO_ALIGNMENT       0x200000

/* A block of the screen's layout is 64 KB and 128 x 128 pixels. */
#define PROSPERO_BLOCK       128
#define PROSPERO_BLOCK_BYTES 65536

/* Not declared by orbsdk's headers yet. */
typedef struct
{
    Uint32 unknown00;
    Uint32 tiling;
    Uint32 unknown08;
    Uint32 width;
    Uint32 height;
    Uint32 unknown14;
    Uint64 option;
    Uint64 format;
    Uint8 unknown28[0x28];
} PROSPERO_BufferAttribute;
typedef struct
{
    void *pixels;
    void *metadata;
    void *zero[2];
} PROSPERO_Buffer;
SDL_COMPILE_TIME_ASSERT(PROSPERO_BufferAttribute, sizeof(PROSPERO_BufferAttribute) == 0x50);
SDL_COMPILE_TIME_ASSERT(PROSPERO_Buffer, sizeof(PROSPERO_Buffer) == 0x20);
extern void PROSPERO_SetBufferAttribute(PROSPERO_BufferAttribute *attribute, Uint64 format, Uint32 tiling, Uint32 width,
                                        Uint32 height, Uint64 option, Uint32 at_0x30, Uint64 at_0x28)
    __asm__("sceVideoOutSetBufferAttribute2");
extern int32_t PROSPERO_RegisterBuffers(int32_t handle, int32_t set, int32_t first, const PROSPERO_Buffer *buffers, int32_t count,
                                        const PROSPERO_BufferAttribute *attribute, Uint32 category, void *option)
    __asm__("sceVideoOutRegisterBuffers2");

typedef struct
{
    int32_t handle;
    int64_t memory;
    size_t memory_size;
    Uint8 *buffers[PROSPERO_BUFFERS];
    SDL_bool registered;
    int next;
    Uint64 frames;
    Uint16 tile_x[PROSPERO_BLOCK];
    Uint16 tile_y[PROSPERO_BLOCK];
} SDL_VideoData;

typedef struct SDL_WindowData
{
    ORBIS_GLWindow gl;
    SDL_Surface *surface;
} SDL_WindowData;

static SDL_Window *prospero_window = NULL;

static void PROSPERO_Log(SDL_PRINTF_FORMAT_STRING const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
static void PROSPERO_Log(const char *fmt, ...)
{
    char line[256];
    va_list ap;

    va_start(ap, fmt);
    SDL_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (orbis_log_enabled()) {
        orbis_log("SDL_PROSPERO_VIDEO: %s", line);
    } else {
        SDL_Log("SDL_PROSPERO_VIDEO: %s", line);
    }
}

/*****************************************************************************/
/* The screen                                                                */
/*****************************************************************************/

static Uint16 PROSPERO_Parity(int v)
{
    return (Uint16)(__builtin_popcount((unsigned)v) & 1);
}

/* A pixel's place in its block is tile_x[x] ^ tile_y[y]. The table says, for each bit of that place, which bits
 * of x and of y it is the parity of. */
static void PROSPERO_InitTiles(SDL_VideoData *data)
{
    static const Uint8 from[16][2] = {
        { 0, 0 }, { 0, 0 }, { 1, 0 }, { 2, 0 }, { 0, 1 }, { 0, 2 }, { 0, 4 }, { 4, 0 },
        { 8, 8 }, { 16, 16 }, { 64, 32 }, { 32, 64 }, { 0, 8 }, { 16, 0 }, { 0, 64 }, { 64, 0 }
    };
    int i, bit;

    for (i = 0; i < PROSPERO_BLOCK; ++i) {
        for (bit = 0; bit < 16; ++bit) {
            data->tile_x[i] |= PROSPERO_Parity(i & from[bit][0]) << bit;
            data->tile_y[i] |= PROSPERO_Parity(i & from[bit][1]) << bit;
        }
    }
}

/* Four neighbouring pixels lie together, so they move as one. */
static void PROSPERO_Tile(const SDL_VideoData *data, Uint8 *to, const SDL_Surface *from)
{
    const __m128i opaque = _mm_set1_epi32((int)0xff000000);
    const int row_blocks = (PROSPERO_SCREEN_WIDTH + PROSPERO_BLOCK - 1) / PROSPERO_BLOCK;
    int x, y;

    for (y = 0; y < PROSPERO_SCREEN_HEIGHT; ++y) {
        const Uint8 *source = (const Uint8 *)from->pixels + (size_t)y * from->pitch;
        Uint8 *row = to + (size_t)(y / PROSPERO_BLOCK) * row_blocks * PROSPERO_BLOCK_BYTES;
        const Uint16 place = data->tile_y[y % PROSPERO_BLOCK];
        for (x = 0; x < PROSPERO_SCREEN_WIDTH; x += 4) {
            Uint8 *block = row + (size_t)(x / PROSPERO_BLOCK) * PROSPERO_BLOCK_BYTES;
            const __m128i pixels = _mm_loadu_si128((const __m128i *)(source + (size_t)x * 4));
            _mm_store_si128((__m128i *)(block + (data->tile_x[x % PROSPERO_BLOCK] ^ place)), _mm_or_si128(pixels, opaque));
        }
    }
    _mm_sfence();
}

static int PROSPERO_WaitForFlip(const SDL_VideoData *data)
{
    const Uint64 start = SDL_GetTicks64();

    while (sceVideoOutIsFlipPending(data->handle) > 0) {
        if (SDL_GetTicks64() - start > 1000) {
            return SDL_SetError("the screen did not change within a second");
        }
        sceKernelUsleep(200);
    }
    return 0;
}

static int PROSPERO_OpenScreen(SDL_VideoData *data)
{
    const int blocks = ((PROSPERO_SCREEN_WIDTH + PROSPERO_BLOCK - 1) / PROSPERO_BLOCK) *
                       ((PROSPERO_SCREEN_HEIGHT + PROSPERO_BLOCK - 1) / PROSPERO_BLOCK);
    const size_t size = ((size_t)blocks * PROSPERO_BLOCK_BYTES + PROSPERO_ALIGNMENT - 1) & ~(size_t)(PROSPERO_ALIGNMENT - 1);
    PROSPERO_BufferAttribute attribute;
    PROSPERO_Buffer list[PROSPERO_BUFFERS];
    void *at = NULL;
    int32_t rc;
    int i;

    data->handle = sceVideoOutOpen(PROSPERO_USER_SYSTEM, 0, 0, NULL);
    if (data->handle < 0) {
        return SDL_SetError("sceVideoOutOpen failed: 0x%08x", (unsigned)data->handle);
    }

    rc = sceKernelAllocateMainDirectMemory(size * PROSPERO_BUFFERS, PROSPERO_ALIGNMENT, PROSPERO_MEMORY_DISPLAY, &data->memory);
    if (rc < 0) {
        return SDL_SetError("no memory for the screen: 0x%08x", (unsigned)rc);
    }
    data->memory_size = size * PROSPERO_BUFFERS;
    rc = sceKernelMapDirectMemory(&at, data->memory_size, PROSPERO_PROT_CPU_GPU_RW, 0, data->memory, PROSPERO_ALIGNMENT);
    if (rc < 0) {
        return SDL_SetError("the screen's memory cannot be mapped: 0x%08x", (unsigned)rc);
    }
    SDL_zeroa(list);
    for (i = 0; i < PROSPERO_BUFFERS; ++i) {
        data->buffers[i] = (Uint8 *)at + size * i;
        list[i].pixels = data->buffers[i];
    }

    PROSPERO_SetBufferAttribute(&attribute, PROSPERO_FORMAT_BGRA, 0, PROSPERO_SCREEN_WIDTH, PROSPERO_SCREEN_HEIGHT, 0, 0, 0);
    rc = PROSPERO_RegisterBuffers(data->handle, 0, 0, list, PROSPERO_BUFFERS, &attribute, 0, NULL);
    if (rc < 0) {
        return SDL_SetError("sceVideoOutRegisterBuffers2 failed: 0x%08x", (unsigned)rc);
    }
    data->registered = SDL_TRUE;
    sceVideoOutSetFlipRate(data->handle, 0);
    PROSPERO_InitTiles(data);
    return 0;
}

static void PROSPERO_CloseScreen(SDL_VideoData *data)
{
    if (data->registered) {
        int32_t rc = -1;
        int tries;
        /* A set on the screen cannot be unregistered, so blank it first. */
        PROSPERO_WaitForFlip(data);
        sceVideoOutSubmitFlip(data->handle, -1, PROSPERO_FLIP_VSYNC, 0);
        PROSPERO_WaitForFlip(data);
        for (tries = 0; tries < 100 && (rc = sceVideoOutUnregisterBuffers(data->handle, 0)) < 0; ++tries) {
            sceKernelUsleep(1000);
        }
        if (rc < 0) {
            PROSPERO_Log("sceVideoOutUnregisterBuffers failed: 0x%08x", (unsigned)rc);
        }
        data->registered = SDL_FALSE;
    }
    if (data->handle >= 0) {
        sceVideoOutClose(data->handle);
        data->handle = -1;
    }
    if (data->memory_size) {
        if (data->buffers[0]) {
            sceKernelMunmap(data->buffers[0], data->memory_size);
        }
        sceKernelReleaseDirectMemory(data->memory, data->memory_size);
        data->memory_size = 0;
    }
}

/*****************************************************************************/
/* The device                                                                */
/*****************************************************************************/

static void PROSPERO_VideoQuit(_THIS)
{
    SDL_VideoData *data = (SDL_VideoData *)_this->driverdata;

    if (data) {
        PROSPERO_CloseScreen(data);
        SDL_free(data);
        _this->driverdata = NULL;
    }
}

static int PROSPERO_VideoInit(_THIS)
{
    SDL_VideoData *data = (SDL_VideoData *)SDL_calloc(1, sizeof(*data));
    SDL_DisplayMode mode;

    if (!data) {
        return SDL_OutOfMemory();
    }
    data->handle = -1;
    _this->driverdata = data;
    SDL_zero(mode);
    mode.format = SDL_PIXELFORMAT_RGB888;
    mode.w = PROSPERO_SCREEN_WIDTH;
    mode.h = PROSPERO_SCREEN_HEIGHT;
    mode.refresh_rate = PROSPERO_REFRESH_RATE;
    if (SDL_AddBasicVideoDisplay(&mode) < 0) {
        PROSPERO_VideoQuit(_this);
        return -1;
    }
    ORBIS_InitInput();
    return 0;
}

static void PROSPERO_GetDisplayModes(_THIS, SDL_VideoDisplay *display)
{
    SDL_AddDisplayMode(display, &display->current_mode);
}

static int PROSPERO_SetDisplayMode(_THIS, SDL_VideoDisplay *display, SDL_DisplayMode *mode)
{
    return 0;
}

static void PROSPERO_PumpEvents(_THIS)
{
    /* No window system. The joystick subsystem polls the pad. */
    ORBIS_PumpInput(prospero_window);
    ORBIS_PumpScreenKeyboard(prospero_window);
}

/*****************************************************************************/
/* The window                                                                */
/*****************************************************************************/

static int PROSPERO_CreateWindow(_THIS, SDL_Window *window)
{
    SDL_WindowData *data;

    if (prospero_window && prospero_window != window) {
        return SDL_SetError("prospero: only one window is supported");
    }
    data = (SDL_WindowData *)SDL_calloc(1, sizeof(SDL_WindowData));
    if (!data) {
        return SDL_OutOfMemory();
    }
    data->gl.egl_surface = EGL_NO_SURFACE;
    if (window->flags & SDL_WINDOW_OPENGL) {
        /* The process can open the video output once, and here Mesa does. */
        PROSPERO_CloseScreen((SDL_VideoData *)_this->driverdata);
        if (ORBIS_GL_CreateWindowSurface(_this, &data->gl) < 0) {
            SDL_free(data);
            return -1;
        }
    }
    window->driverdata = data;

    /* Always the whole screen, whatever was asked for. */
    window->x = 0;
    window->y = 0;
    window->w = PROSPERO_SCREEN_WIDTH;
    window->h = PROSPERO_SCREEN_HEIGHT;
    window->flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS;
    window->flags &= ~SDL_WINDOW_RESIZABLE;
    prospero_window = window;

    SDL_SetMouseFocus(window);
    SDL_SetKeyboardFocus(window);
    return 0;
}

static void PROSPERO_ShowWindow(_THIS, SDL_Window *window)
{
    SDL_SetMouseFocus(window);
    SDL_SetKeyboardFocus(window);
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_EXPOSED, 0, 0);
}

static void PROSPERO_HideWindow(_THIS, SDL_Window *window)
{
}

static void PROSPERO_SetWindowFullscreen(_THIS, SDL_Window *window, SDL_VideoDisplay *display, SDL_bool fullscreen)
{
}

static void PROSPERO_DestroyWindowFramebuffer(_THIS, SDL_Window *window)
{
    SDL_WindowData *data = (SDL_WindowData *)window->driverdata;

    if (data) {
        SDL_FreeSurface(data->surface);
        data->surface = NULL;
    }
}

static void PROSPERO_DestroyWindow(_THIS, SDL_Window *window)
{
    PROSPERO_DestroyWindowFramebuffer(_this, window);
    if (window->driverdata) {
        ORBIS_GL_DestroyWindowSurface(_this, window);
    }
    SDL_free(window->driverdata);
    window->driverdata = NULL;
    if (prospero_window == window) {
        prospero_window = NULL;
    }
}

static int PROSPERO_CreateWindowFramebuffer(_THIS, SDL_Window *window, Uint32 *format, void **pixels, int *pitch)
{
    SDL_VideoData *screen = (SDL_VideoData *)_this->driverdata;
    SDL_WindowData *data = (SDL_WindowData *)window->driverdata;

    /* The process can open the video output once, and a Vulkan swapchain needs it for itself. */
    if (!screen->registered) {
        if (PROSPERO_OpenScreen(screen) < 0) {
            PROSPERO_Log("%s", SDL_GetError());
            PROSPERO_CloseScreen(screen);
            return -1;
        }
        PROSPERO_Log("screen %dx%d at %d Hz, drawn by the CPU", PROSPERO_SCREEN_WIDTH, PROSPERO_SCREEN_HEIGHT, PROSPERO_REFRESH_RATE);
    }
    PROSPERO_DestroyWindowFramebuffer(_this, window);
    /* Drawing happens here and not in the screen's memory, which is laid out in blocks and slow to read. */
    data->surface = SDL_CreateRGBSurfaceWithFormat(0, PROSPERO_SCREEN_WIDTH, PROSPERO_SCREEN_HEIGHT, 32, SDL_PIXELFORMAT_RGB888);
    if (!data->surface) {
        return -1;
    }
    *format = SDL_PIXELFORMAT_RGB888;
    *pixels = data->surface->pixels;
    *pitch = data->surface->pitch;
    return 0;
}

static int PROSPERO_UpdateWindowFramebuffer(_THIS, SDL_Window *window, const SDL_Rect *rects, int numrects)
{
    SDL_VideoData *screen = (SDL_VideoData *)_this->driverdata;
    SDL_WindowData *data = (SDL_WindowData *)window->driverdata;
    int32_t rc;

    if (!data || !data->surface) {
        return SDL_SetError("prospero: the window has no framebuffer");
    }

    /* Until the last flip is done, the next buffer is still on the screen. This wait is also the vertical sync.
     * The buffers alternate, so each gets the whole picture and not only the changed rectangles. */
    if (PROSPERO_WaitForFlip(screen) < 0) {
        return -1;
    }
    PROSPERO_Tile(screen, screen->buffers[screen->next], data->surface);
    rc = sceVideoOutSubmitFlip(screen->handle, screen->next, PROSPERO_FLIP_VSYNC, (int64_t)screen->frames);
    if (rc < 0) {
        return SDL_SetError("sceVideoOutSubmitFlip failed: 0x%08x", (unsigned)rc);
    }
    if (screen->frames == 0) {
        sceSystemServiceHideSplashScreen();
        PROSPERO_Log("first frame");
    }
    ++screen->frames;
    screen->next = (screen->next + 1) % PROSPERO_BUFFERS;
    return 0;
}

/*****************************************************************************/
/* Message boxes: no system dialog is wired up; log the text and pick the default button. */
/*****************************************************************************/

static int PROSPERO_ShowMessageBoxImpl(const SDL_MessageBoxData *box, int *buttonid)
{
    int i, chosen = box->numbuttons > 0 ? box->buttons[0].buttonid : -1;

    PROSPERO_Log("message box \"%s\": %s", box->title ? box->title : "", box->message ? box->message : "");
    for (i = 0; i < box->numbuttons; ++i) {
        if (box->buttons[i].flags & SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT) {
            chosen = box->buttons[i].buttonid;
            break;
        }
    }
    if (buttonid) {
        *buttonid = chosen;
    }
    return 0;
}

static int PROSPERO_ShowMessageBox(_THIS, const SDL_MessageBoxData *box, int *buttonid)
{
    return PROSPERO_ShowMessageBoxImpl(box, buttonid);
}

/*****************************************************************************/
/* Bootstrap                                                                 */
/*****************************************************************************/

static void PROSPERO_DeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static SDL_VideoDevice *PROSPERO_CreateDevice(void)
{
    SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(SDL_VideoDevice));

    if (!device) {
        SDL_OutOfMemory();
        return NULL;
    }
    device->free = PROSPERO_DeleteDevice;
    device->quirk_flags = VIDEO_DEVICE_QUIRK_FULLSCREEN_ONLY | VIDEO_DEVICE_QUIRK_DISABLE_DISPLAY_MODE_SWITCHING;

    device->VideoInit = PROSPERO_VideoInit;
    device->VideoQuit = PROSPERO_VideoQuit;
    device->GetDisplayModes = PROSPERO_GetDisplayModes;
    device->SetDisplayMode = PROSPERO_SetDisplayMode;
    device->PumpEvents = PROSPERO_PumpEvents;
    ORBIS_InitScreenKeyboard(device);

    device->CreateSDLWindow = PROSPERO_CreateWindow;
    device->ShowWindow = PROSPERO_ShowWindow;
    device->HideWindow = PROSPERO_HideWindow;
    device->SetWindowFullscreen = PROSPERO_SetWindowFullscreen;
    device->DestroyWindow = PROSPERO_DestroyWindow;
    device->CreateWindowFramebuffer = PROSPERO_CreateWindowFramebuffer;
    device->UpdateWindowFramebuffer = PROSPERO_UpdateWindowFramebuffer;
    device->DestroyWindowFramebuffer = PROSPERO_DestroyWindowFramebuffer;

    ORBIS_GL_Init(device);
    device->ShowMessageBox = PROSPERO_ShowMessageBox;
    ORBIS_Vulkan_Init(device);
    return device;
}

VideoBootStrap PROSPERO_bootstrap = {
    "prospero",
    "PlayStation 5 video driver",
    PROSPERO_CreateDevice,
    PROSPERO_ShowMessageBoxImpl
};

#endif /* SDL_VIDEO_DRIVER_PROSPERO */

/* vi: set ts=4 sw=4 expandtab: */
