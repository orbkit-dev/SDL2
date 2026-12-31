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

/* PlayStation 4 (OpenOrbis) video driver: one fullscreen EGL window on Mesa's EGL "orbis" platform.
 *
 *     SDL_GL_SwapWindow -> eglSwapBuffers -> zink/kopper -> VK_EXT_headless_surface -> wsi_orbis -> flip
 *
 * Facts this driver is built around (mesa-ps4 platform_orbis.c, glrun.c, RetroArch orbis_gl_ctx.c):
 *   - EGL_DEFAULT_DISPLAY selects the orbis platform; Mesa is linked statically (see SDL_egl.c).
 *   - The native window must be NON-NULL - (EGLNativeWindowType)1 - or the EGL core rejects it with
 *     EGL_BAD_NATIVE_WINDOW. The value is otherwise ignored, and the core allows one live surface per
 *     token, which matches the one scan-out.
 *   - The platform only exposes R8G8B8A8 configs (UNORM/sRGB). A B-first config would swap red and
 *     blue silently; since it is never offered, whatever SDL_EGL_ChooseConfig picks is R-first.
 *   - The surface is always the scan-out size (1920x1080; ORBIS_EGL_MODE=WxH overrides in Mesa).
 *   - Swap interval is pinned to 1 (vsync flip); eglSwapInterval cannot change it.
 *   - Desktop GL (EGL_OPENGL_API, core or compat) and GLES both work; there is no libGL, desktop-only
 *     entry points are reached with eglGetProcAddress.
 *   - No cursor. The keyboard and the mouse are in src/core/orbis; the pad is the joystick subsystem's business.
 */

#include "../../SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_ORBIS

#include <stdarg.h>
#include <orbis_log.h> /* orbsdk liborbis: routed to the /data log file and klog once ps4_app_init() registered a sink */

#include "SDL_video.h"
#include "SDL_hints.h"
#include "SDL_messagebox.h"
#include "SDL_timer.h"
#include "../SDL_sysvideo.h"
#include "../SDL_egl_c.h"
#include "../../events/SDL_events_c.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"
#include "../../events/SDL_windowevents_c.h"

#include "../../core/orbis/SDL_orbisinput.h"
#include "../../core/orbis/SDL_orbisgl.h"
#include "SDL_orbisvideo.h"

#define ORBIS_LOG_PREFIX "SDL_ORBIS_VIDEO: "

static SDL_Window *orbis_window = NULL; /* the one window that owns the scan-out surface */
static void ORBIS_Log(const char *fmt, ...)
{
    char line[512];
    va_list ap;

    va_start(ap, fmt);
    SDL_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);

    /* orbis_log is a no-op until the application registers a sink; SDL_LogDebug is for anything
     * that hooked SDL's own log output instead. */
    orbis_log(ORBIS_LOG_PREFIX "%s", line);
    SDL_LogDebug(SDL_LOG_CATEGORY_VIDEO, ORBIS_LOG_PREFIX "%s", line);
}

static void ORBIS_GetScreenSize(int *w, int *h)
{
    /* Must agree with Mesa's orbis_get_scanout_size(), which reads the same variable. */
    const char *mode = SDL_getenv("ORBIS_EGL_MODE");
    int mw = 0, mh = 0;
    if (mode && SDL_sscanf(mode, "%dx%d", &mw, &mh) == 2 && mw > 0 && mh > 0) {
        *w = mw;
        *h = mh;
    } else {
        *w = ORBIS_SCREEN_WIDTH;
        *h = ORBIS_SCREEN_HEIGHT;
    }
}

/*****************************************************************************/
/* Display                                                                   */
/*****************************************************************************/

static int ORBIS_VideoInit(_THIS)
{
    SDL_VideoDisplay display;
    SDL_DisplayMode mode;

    SDL_zero(mode);
    ORBIS_GetScreenSize(&mode.w, &mode.h);
    mode.refresh_rate = ORBIS_REFRESH_RATE;
    mode.format = SDL_PIXELFORMAT_ABGR8888; /* R8G8B8A8 byte order, what the scan-out really is */
    mode.driverdata = NULL;

    SDL_zero(display);
    display.name = (char *)"PS4 video out";
    display.desktop_mode = mode;
    display.current_mode = mode;
    display.driverdata = NULL;

    if (SDL_AddVideoDisplay(&display, SDL_FALSE) < 0) {
        return -1;
    }

    ORBIS_InitInput();
    ORBIS_Log("video init - one display %dx%d@%d", mode.w, mode.h, mode.refresh_rate);
    return 0;
}

static void ORBIS_VideoQuit(_THIS)
{
}

static void ORBIS_GetDisplayModes(_THIS, SDL_VideoDisplay *display)
{
    SDL_AddDisplayMode(display, &display->current_mode);
}

static int ORBIS_SetDisplayMode(_THIS, SDL_VideoDisplay *display, SDL_DisplayMode *mode)
{
    /* There is only the one mode; Mesa/WSI own the video-out configuration. */
    return 0;
}

/*****************************************************************************/
/* Windows                                                                   */
/*****************************************************************************/

static int ORBIS_CreateWindow(_THIS, SDL_Window *window)
{
    SDL_WindowData *data;
    int w, h;

    if (orbis_window && orbis_window != window) {
        return SDL_SetError("orbis: only one window is supported (one scan-out)");
    }

    data = (SDL_WindowData *)SDL_calloc(1, sizeof(SDL_WindowData));
    if (!data) {
        return SDL_OutOfMemory();
    }
    data->egl_surface = EGL_NO_SURFACE;

    /* Always the whole screen, whatever was asked for. */
    ORBIS_GetScreenSize(&w, &h);
    window->x = 0;
    window->y = 0;
    window->w = w;
    window->h = h;
    window->flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS;
    window->flags &= ~SDL_WINDOW_RESIZABLE;

    if (window->flags & SDL_WINDOW_OPENGL) {
        if (ORBIS_GL_CreateWindowSurface(_this, data) < 0) {
            SDL_free(data);
            return -1;
        }
    }

    window->driverdata = data;
    orbis_window = window;

    /* There is no window system to hand out focus, so the one window has it from the start. */
    SDL_SetMouseFocus(window);
    SDL_SetKeyboardFocus(window);

    ORBIS_Log("window created %dx%d (%s)", w, h, (window->flags & SDL_WINDOW_OPENGL) ? "OpenGL" : "no GL surface");
    return 0;
}

static int ORBIS_CreateWindowFrom(_THIS, SDL_Window *window, const void *data)
{
    return SDL_Unsupported();
}

static void ORBIS_ShowWindow(_THIS, SDL_Window *window)
{
    SDL_SetMouseFocus(window);
    SDL_SetKeyboardFocus(window);
    SDL_SendWindowEvent(window, SDL_WINDOWEVENT_EXPOSED, 0, 0);
}

static void ORBIS_HideWindow(_THIS, SDL_Window *window)
{
}

static void ORBIS_SetWindowFullscreen(_THIS, SDL_Window *window, SDL_VideoDisplay *display, SDL_bool fullscreen)
{
    /* Always fullscreen. */
}

static void ORBIS_DestroyWindow(_THIS, SDL_Window *window)
{
    SDL_WindowData *data = (SDL_WindowData *)window->driverdata;

    if (data) {
        ORBIS_GL_DestroyWindowSurface(_this, window);
        SDL_free(data);
        window->driverdata = NULL;
    }
    if (orbis_window == window) {
        orbis_window = NULL;
    }
}

/*****************************************************************************/
/* App lifecycle: PS button / system UI overlay / background execution       */
/*****************************************************************************/

/* ⚠ NOT FROM THE SDK HEADER: OpenOrbis 0.5.4's <orbis/SystemService.h> declares both functions as
 * `void f()` and has no status/event types. Layouts as in Sony's SDK (SceSystemServiceStatus: eventNum +
 * five bools + 125 reserved bytes; SceSystemServiceEvent: eventType + an 8192-byte parameter union), with
 * extra tail room so a layout mistake cannot write past the buffer. Bound through asm labels so these
 * prototypes never clash with the header's. libSceSystemService is already linked (stubs export both).
 *
 * What the system tells an application (and what it does not):
 *   - PS button / quick menu: the system UI is overlaid and the app keeps running with the pad taken away
 *     -> isSystemUiOverlaid / isInBackgroundExecution. Mapped to SDL_WINDOWEVENT_FOCUS_LOST / _GAINED
 *     through the keyboard focus (the engine auto-pauses, and saves its settings, on focus loss).
 *   - Another app started / rest mode: the process is suspended outright; afterwards the event queue
 *     carries SCE_SYSTEM_SERVICE_EVENT_ON_RESUME (logged, plus the stall of the main loop).
 *   - "Close application": the process is killed, there is NO event to react to - which is why state is
 *     saved when focus is lost (closing always goes through the overlaid system UI first). */
typedef struct
{
    int32_t eventNum;
    uint8_t isSystemUiOverlaid;
    uint8_t isInBackgroundExecution;
    uint8_t isCpuMode7CpuNormal;
    uint8_t isGameLiveStreamingOnAir;
    uint8_t isOutOfVrPlayArea;
    uint8_t reserved[125];
    uint8_t guard[256];
} ORBIS_SystemServiceStatus;

typedef struct
{
    int32_t eventType;
    uint8_t data[8192];
    uint8_t guard[256];
} ORBIS_SystemServiceEvent;

#define ORBIS_SYSTEM_SERVICE_EVENT_ON_RESUME 0x10000000

extern int32_t ORBIS_sceSystemServiceGetStatus(ORBIS_SystemServiceStatus *status) __asm__("sceSystemServiceGetStatus");
extern int32_t ORBIS_sceSystemServiceReceiveEvent(ORBIS_SystemServiceEvent *event) __asm__("sceSystemServiceReceiveEvent");

#define ORBIS_LIFECYCLE_POLL_MS  100  /* status is IPC to the shell; ~10 polls per second are plenty */
#define ORBIS_LIFECYCLE_STALL_MS 1500 /* a longer gap between pumps = the process was suspended (or hung) */

static SDL_bool orbis_lifecycle_disabled = SDL_FALSE;
static SDL_bool orbis_lifecycle_have_state = SDL_FALSE;
static SDL_bool orbis_lifecycle_focused = SDL_TRUE;
static Uint32 orbis_lifecycle_last_poll = 0;
static Uint32 orbis_lifecycle_last_pump = 0;
static int orbis_lifecycle_failures = 0;

static void ORBIS_LifecycleLog(const char *fmt, ...)
{
    char line[256];
    va_list ap;

    va_start(ap, fmt);
    SDL_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    orbis_log("SDL_ORBIS_LIFECYCLE: %s", line);
}

static const char *ORBIS_EventName(int32_t type)
{
    switch (type) {
    case 0x10000000: return "ON_RESUME";
    case 0x10000001: return "GAME_LIVE_STREAMING_STATUS_UPDATE";
    case 0x10000002: return "SESSION_INVITATION";
    case 0x10000003: return "ENTITLEMENT_UPDATE";
    case 0x10000004: return "GAME_CUSTOM_DATA";
    case 0x10000005: return "DISPLAY_SAFE_AREA_UPDATE";
    case 0x10000006: return "URL_OPEN";
    case 0x10000007: return "LAUNCH_APP";
    case 0x10000008: return "APP_LAUNCH_LINK";
    case 0x10000009: return "ADDCONTENT_INSTALL";
    case 0x1000000c: return "PLAYGO_LOCUS_UPDATE";
    default: return "other";
    }
}

static void ORBIS_PollLifecycle(void)
{
    static ORBIS_SystemServiceStatus status; /* main thread only; static keeps 8 KiB off the stack */
    static ORBIS_SystemServiceEvent event;
    const Uint32 now = SDL_GetTicks();
    SDL_bool focused;
    int32_t rc;

    if (orbis_lifecycle_last_pump != 0 && (Uint32)(now - orbis_lifecycle_last_pump) > ORBIS_LIFECYCLE_STALL_MS) {
        ORBIS_LifecycleLog("main loop was stalled for %u ms (suspended?)", (unsigned)(now - orbis_lifecycle_last_pump));
        orbis_lifecycle_last_poll = 0; /* poll right away */
    }
    orbis_lifecycle_last_pump = now;

    if (orbis_lifecycle_disabled) {
        return;
    }
    if (orbis_lifecycle_last_poll != 0 && (Uint32)(now - orbis_lifecycle_last_poll) < ORBIS_LIFECYCLE_POLL_MS) {
        return;
    }
    orbis_lifecycle_last_poll = now ? now : 1;

    SDL_zero(status);
    rc = ORBIS_sceSystemServiceGetStatus(&status);
    if (rc < 0) {
        if (++orbis_lifecycle_failures <= 3) {
            ORBIS_LifecycleLog("sceSystemServiceGetStatus rc=0x%08x", (unsigned)rc);
        }
        if (orbis_lifecycle_failures >= 20) {
            ORBIS_LifecycleLog("sceSystemServiceGetStatus keeps failing - lifecycle polling disabled");
            orbis_lifecycle_disabled = SDL_TRUE;
        }
        return;
    }
    orbis_lifecycle_failures = 0;

    /* The queue is drained so it cannot fill up; nothing in it asks the application to quit. */
    if (status.eventNum > 0) {
        int i;
        for (i = 0; i < status.eventNum && i < 8; ++i) {
            SDL_zero(event);
            rc = ORBIS_sceSystemServiceReceiveEvent(&event);
            if (rc < 0) {
                ORBIS_LifecycleLog("sceSystemServiceReceiveEvent rc=0x%08x", (unsigned)rc);
                break;
            }
            ORBIS_LifecycleLog("system event 0x%08x (%s)", (unsigned)event.eventType, ORBIS_EventName(event.eventType));
        }
    }

    focused = (status.isSystemUiOverlaid || status.isInBackgroundExecution) ? SDL_FALSE : SDL_TRUE;
    if (!orbis_lifecycle_have_state) {
        orbis_lifecycle_have_state = SDL_TRUE;
        ORBIS_LifecycleLog("status polling up: system UI overlaid %d, background execution %d, events %d",
                           (int)status.isSystemUiOverlaid, (int)status.isInBackgroundExecution, (int)status.eventNum);
    }
    if (focused == orbis_lifecycle_focused) {
        return;
    }
    orbis_lifecycle_focused = focused;

    ORBIS_LifecycleLog("%s (system UI overlaid %d, background execution %d)", focused ? "focus gained" : "focus lost",
                       (int)status.isSystemUiOverlaid, (int)status.isInBackgroundExecution);
    if (orbis_window) {
        /* SDL_SetKeyboardFocus sends SDL_WINDOWEVENT_FOCUS_LOST / _GAINED to the window. No minimize on
         * focus loss: the device has VIDEO_DEVICE_QUIRK_DISABLE_DISPLAY_MODE_SWITCHING. */
        SDL_SetKeyboardFocus(focused ? orbis_window : NULL);
    }
}

static void ORBIS_PumpEvents(_THIS)
{
    /* No window system events exist; the pad is polled by the joystick subsystem. */
    ORBIS_PollLifecycle();
    ORBIS_PumpInput(orbis_window);
    ORBIS_PumpScreenKeyboard(orbis_window);
}

/*****************************************************************************/
/* Message boxes: no system dialog is wired up; log the text and pick the default button. */
/*****************************************************************************/

static int ORBIS_ShowMessageBoxImpl(const SDL_MessageBoxData *messageboxdata, int *buttonid)
{
    int i;
    int chosen = -1;

    orbis_log(ORBIS_LOG_PREFIX "message box \"%s\": %s",
              messageboxdata->title ? messageboxdata->title : "",
              messageboxdata->message ? messageboxdata->message : "");
    for (i = 0; i < messageboxdata->numbuttons; ++i) {
        if (messageboxdata->buttons[i].flags & SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT) {
            chosen = messageboxdata->buttons[i].buttonid;
            break;
        }
    }
    if (chosen < 0 && messageboxdata->numbuttons > 0) {
        chosen = messageboxdata->buttons[0].buttonid;
    }
    if (buttonid) {
        *buttonid = chosen;
    }
    return 0;
}

static int ORBIS_ShowMessageBox(_THIS, const SDL_MessageBoxData *messageboxdata, int *buttonid)
{
    return ORBIS_ShowMessageBoxImpl(messageboxdata, buttonid);
}

/*****************************************************************************/
/* Bootstrap                                                                 */
/*****************************************************************************/

static void ORBIS_DeleteDevice(SDL_VideoDevice *device)
{
    SDL_free(device);
}

static SDL_VideoDevice *ORBIS_CreateDevice(void)
{
    SDL_VideoDevice *device = (SDL_VideoDevice *)SDL_calloc(1, sizeof(SDL_VideoDevice));
    if (!device) {
        SDL_OutOfMemory();
        return NULL;
    }

    device->free = ORBIS_DeleteDevice;
    device->quirk_flags = VIDEO_DEVICE_QUIRK_FULLSCREEN_ONLY | VIDEO_DEVICE_QUIRK_DISABLE_DISPLAY_MODE_SWITCHING;

    device->VideoInit = ORBIS_VideoInit;
    device->VideoQuit = ORBIS_VideoQuit;
    device->GetDisplayModes = ORBIS_GetDisplayModes;
    device->SetDisplayMode = ORBIS_SetDisplayMode;

    device->CreateSDLWindow = ORBIS_CreateWindow;
    device->CreateSDLWindowFrom = ORBIS_CreateWindowFrom;
    device->ShowWindow = ORBIS_ShowWindow;
    device->HideWindow = ORBIS_HideWindow;
    device->SetWindowFullscreen = ORBIS_SetWindowFullscreen;
    device->DestroyWindow = ORBIS_DestroyWindow;

    /* No CreateWindowFramebuffer: SDL_GetWindowSurface() falls back to a streaming texture on the
     * GLES2 renderer (SDL_VIDEO_RENDER_OGL_ES2), which recreates the window with SDL_WINDOW_OPENGL. */

    ORBIS_GL_Init(device);
    device->ShowMessageBox = ORBIS_ShowMessageBox;
    device->PumpEvents = ORBIS_PumpEvents;
    ORBIS_InitScreenKeyboard(device);
    ORBIS_Vulkan_Init(device);

    return device;
}

VideoBootStrap ORBIS_bootstrap = {
    "orbis",
    "PS4 EGL video driver (Mesa zink/RADV)",
    ORBIS_CreateDevice,
    ORBIS_ShowMessageBoxImpl
};

#endif /* SDL_VIDEO_DRIVER_ORBIS */

/* vi: set ts=4 sw=4 expandtab: */
