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

/* A USB keyboard and mouse through libSceKeyboard and libSceMouse. The PlayStation 4's behaviour is measured on the
 * console. The PlayStation 5's records have the same layout by its libraries' code. */

#include <stdarg.h>

#include "SDL_timer.h"
#include "SDL_orbisinput.h"
#include "../../events/SDL_keyboard_c.h"
#include "../../events/SDL_mouse_c.h"

#include <orbis_log.h>

/* Declared here: the headers of the two consoles disagree, and the PlayStation 4's has no prototypes for the mouse. */
extern int32_t ORBIS_UserServiceInitialize(const int32_t *priority) __asm__("sceUserServiceInitialize");
extern int32_t ORBIS_UserServiceGetInitialUser(int32_t *user) __asm__("sceUserServiceGetInitialUser");
extern int32_t ORBIS_SysmoduleIsLoaded(uint32_t id) __asm__("sceSysmoduleIsLoaded");
extern int32_t ORBIS_SysmoduleLoadModule(uint32_t id) __asm__("sceSysmoduleLoadModule");
extern int32_t ORBIS_KeyboardInit(void) __asm__("sceKeyboardInit");
extern int32_t ORBIS_KeyboardOpen(int32_t user, int32_t type, int32_t index, void *param) __asm__("sceKeyboardOpen");
extern int32_t ORBIS_KeyboardReadState(int32_t handle, void *record) __asm__("sceKeyboardReadState");
extern int32_t ORBIS_MouseInit(void) __asm__("sceMouseInit");
extern int32_t ORBIS_MouseOpen(int32_t user, int32_t type, int32_t index, void *param) __asm__("sceMouseOpen");
extern int32_t ORBIS_MouseRead(int32_t handle, void *records, int32_t count) __asm__("sceMouseRead");

#define ORBIS_MODULE_KEYBOARD   0x0106
#define ORBIS_MODULE_MOUSE      0x00A9
#define ORBIS_LOWEST_PRIORITY   767
#define ORBIS_KEYS_PER_RECORD   32
#define ORBIS_KEY_ROLL_OVER     1 /* too many keys are down: the record lists none of them */
#define ORBIS_LIGHT_CAPS_LOCK   0x02
#define ORBIS_MODIFIER_SHIFT    0x22
#define ORBIS_MODIFIER_NO_TEXT  0xDD /* Ctrl, Alt and the GUI keys */
#define ORBIS_REPEAT_DELAY      400
#define ORBIS_REPEAT_PERIOD     40
#define ORBIS_RETRY_PERIOD      2000

typedef struct
{
    Uint64 time;
    Uint8 unknown08[8];
    Sint32 connected;
    Sint32 key_count; /* 1 with a key code of 0 when no key is down */
    Uint32 lights;
    Uint32 modifiers; /* a bit for each of the USB usages 0xE0 to 0xE7 */
    Uint16 keys[ORBIS_KEYS_PER_RECORD]; /* USB usages, which SDL's scancodes are too */
} ORBIS_KeyboardRecord;
SDL_COMPILE_TIME_ASSERT(ORBIS_KeyboardRecord, sizeof(ORBIS_KeyboardRecord) == 0x60);

typedef struct
{
    Uint64 time;
    Uint32 connected;
    Uint32 buttons; /* left, right, middle */
    Sint32 x, y;
    Sint32 wheel;
    Sint32 tilt;
    Uint8 guard[32];
} ORBIS_MouseRecord;

typedef struct
{
    const char *name;
    Uint32 module;
    int32_t (*init)(void);
    int32_t (*open)(int32_t user, int32_t type, int32_t index, void *param);
    int32_t handle;
    SDL_bool ready;
    SDL_bool failed;
    SDL_bool said;
    SDL_bool connected;
    Uint32 retry_at;
} ORBIS_Input;

/* A handle stays open as long as the process: the console does not give a closed one back. */
static ORBIS_Input orbis_keyboard = { "keyboard", ORBIS_MODULE_KEYBOARD, ORBIS_KeyboardInit, ORBIS_KeyboardOpen, -1 };
static ORBIS_Input orbis_mouse = { "mouse", ORBIS_MODULE_MOUSE, ORBIS_MouseInit, ORBIS_MouseOpen, -1 };

static Uint8 orbis_keys[256];
static int orbis_repeat_key;
static Uint32 orbis_repeat_at;
static Uint32 orbis_buttons;

static void ORBIS_InputLog(SDL_PRINTF_FORMAT_STRING const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
static void ORBIS_InputLog(const char *fmt, ...)
{
    char line[256];
    va_list ap;

    va_start(ap, fmt);
    SDL_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (orbis_log_enabled()) {
        orbis_log("SDL_ORBIS_INPUT: %s", line);
    } else {
        SDL_Log("SDL_ORBIS_INPUT: %s", line);
    }
}

static SDL_bool ORBIS_OpenInput(ORBIS_Input *input)
{
    const Uint32 now = SDL_GetTicks();
    int32_t user = -1;
    int32_t rc;

    if (input->handle >= 0) {
        return SDL_TRUE;
    }
    if (input->failed || (input->retry_at && !SDL_TICKS_PASSED(now, input->retry_at))) {
        return SDL_FALSE;
    }
    input->retry_at = now + ORBIS_RETRY_PERIOD;

    if (!input->ready) {
        /* A call into a module that is not loaded ends the process. */
        if (ORBIS_SysmoduleIsLoaded(input->module) != 0) {
            rc = ORBIS_SysmoduleLoadModule(input->module);
            if (rc != 0) {
                ORBIS_InputLog("no %s: sceSysmoduleLoadModule 0x%08x", input->name, (unsigned)rc);
                input->failed = SDL_TRUE;
                return SDL_FALSE;
            }
        }
        rc = input->init();
        if (rc < 0) {
            ORBIS_InputLog("no %s: init 0x%08x", input->name, (unsigned)rc);
            input->failed = SDL_TRUE;
            return SDL_FALSE;
        }
        input->ready = SDL_TRUE;
    }

    rc = ORBIS_UserServiceGetInitialUser(&user);
    if (rc >= 0) {
        rc = input->open(user, 0, 0, NULL);
    }
    if (rc < 0) {
        if (!input->said) {
            ORBIS_InputLog("%s: open 0x%08x, trying again", input->name, (unsigned)rc);
            input->said = SDL_TRUE;
        }
        return SDL_FALSE;
    }
    input->handle = rc;
    ORBIS_InputLog("%s: open", input->name);
    return SDL_TRUE;
}

static void ORBIS_SetConnected(ORBIS_Input *input, SDL_bool connected)
{
    if (input->connected != connected) {
        input->connected = connected;
        ORBIS_InputLog("%s: %s", input->name, connected ? "connected" : "disconnected");
    }
}

/* The console reports positions and not characters, so the text is that of a US keyboard. */
static char ORBIS_KeyText(int key, SDL_bool shift, SDL_bool caps)
{
    static const char plain[] = "1234567890\0\0\0\0 -=[]\\\0;'`,./";
    static const char shifted[] = "!@#$%^&*()\0\0\0\0 _+{}|\0:\"~<>?";
    static const char pad[] = "/*-+\0" "1234567890.";

    if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) {
        return (char)((shift != caps ? 'A' : 'a') + (key - SDL_SCANCODE_A));
    }
    if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_SLASH) {
        return (shift ? shifted : plain)[key - SDL_SCANCODE_1];
    }
    if (key >= SDL_SCANCODE_KP_DIVIDE && key <= SDL_SCANCODE_KP_PERIOD) {
        return pad[key - SDL_SCANCODE_KP_DIVIDE];
    }
    return 0;
}

static void ORBIS_PressKey(int key, const ORBIS_KeyboardRecord *record)
{
    char text[2] = { 0, 0 };

    SDL_SendKeyboardKey(SDL_PRESSED, (SDL_Scancode)key);
    if (!(record->modifiers & ORBIS_MODIFIER_NO_TEXT)) {
        text[0] = ORBIS_KeyText(key, (record->modifiers & ORBIS_MODIFIER_SHIFT) != 0,
                                (record->lights & ORBIS_LIGHT_CAPS_LOCK) != 0);
        if (text[0]) {
            SDL_SendKeyboardText(text);
        }
    }
}

static void ORBIS_PumpKeyboard(void)
{
    ORBIS_KeyboardRecord record;
    Uint8 down[256];
    Uint32 now;
    int i;

    if (!ORBIS_OpenInput(&orbis_keyboard)) {
        return;
    }
    SDL_zero(record);
    /* A keyboard that is pulled out is not an error, only a record that says so. */
    if (ORBIS_KeyboardReadState(orbis_keyboard.handle, &record) != 0) {
        SDL_zero(record);
    }
    ORBIS_SetConnected(&orbis_keyboard, record.connected ? SDL_TRUE : SDL_FALSE);

    /* The record lists the keys that are down, so a key that is up is one that is missing. */
    SDL_zeroa(down);
    if (record.connected) {
        for (i = 0; i < record.key_count && i < ORBIS_KEYS_PER_RECORD; ++i) {
            if (record.keys[i] == ORBIS_KEY_ROLL_OVER) {
                return;
            }
            if (record.keys[i] >= SDL_SCANCODE_A && record.keys[i] < SDL_arraysize(down)) {
                down[record.keys[i]] = 1;
            }
        }
        for (i = 0; i < 8; ++i) {
            if (record.modifiers & (1u << i)) {
                down[SDL_SCANCODE_LCTRL + i] = 1;
            }
        }
    }

    now = SDL_GetTicks();
    for (i = SDL_SCANCODE_A; i < (int)SDL_arraysize(down); ++i) {
        if (down[i] == orbis_keys[i]) {
            continue;
        }
        orbis_keys[i] = down[i];
        if (down[i]) {
            ORBIS_PressKey(i, &record);
            if (i < SDL_SCANCODE_LCTRL) {
                orbis_repeat_key = i;
                orbis_repeat_at = now + ORBIS_REPEAT_DELAY;
            }
        } else {
            SDL_SendKeyboardKey(SDL_RELEASED, (SDL_Scancode)i);
            if (orbis_repeat_key == i) {
                orbis_repeat_key = 0;
            }
        }
    }
    if (orbis_repeat_key && SDL_TICKS_PASSED(now, orbis_repeat_at)) {
        ORBIS_PressKey(orbis_repeat_key, &record);
        orbis_repeat_at = now + ORBIS_REPEAT_PERIOD;
    }
}

static void ORBIS_PumpMouse(SDL_Window *window)
{
    static const Uint8 buttons[] = { SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE };
    ORBIS_MouseRecord record;
    Uint32 now_down;
    int i;

    if (!ORBIS_OpenInput(&orbis_mouse)) {
        return;
    }
    /* One record for each call: a request for more gets copies of the same one. 0 means nothing new. */
    SDL_zero(record);
    if (ORBIS_MouseRead(orbis_mouse.handle, &record, 1) <= 0) {
        return;
    }
    ORBIS_SetConnected(&orbis_mouse, record.connected ? SDL_TRUE : SDL_FALSE);

    if (record.connected && (record.x || record.y)) {
        SDL_SendMouseMotion(window, 0, 1, record.x, record.y);
    }
    now_down = record.connected ? record.buttons : 0;
    for (i = 0; i < (int)SDL_arraysize(buttons); ++i) {
        if ((now_down ^ orbis_buttons) & (1u << i)) {
            SDL_SendMouseButton(window, 0, (now_down & (1u << i)) ? SDL_PRESSED : SDL_RELEASED, buttons[i]);
        }
    }
    orbis_buttons = now_down;
    if (record.connected && record.wheel) {
        SDL_SendMouseWheel(window, 0, 0.0f, (float)record.wheel, SDL_MOUSEWHEEL_NORMAL);
    }
}

/* The mouse only ever reports movement, so there is nothing to switch. */
static int ORBIS_SetRelativeMouseMode(SDL_bool enabled)
{
    return 0;
}

void ORBIS_InitInput(void)
{
    const int32_t priority = ORBIS_LOWEST_PRIORITY;

    /* Fails when the program or another part of SDL has done it. */
    ORBIS_UserServiceInitialize(&priority);
    SDL_GetMouse()->SetRelativeMouseMode = ORBIS_SetRelativeMouseMode;
}

void ORBIS_PumpInput(SDL_Window *window)
{
    if (!window) {
        return;
    }
    ORBIS_PumpKeyboard();
    ORBIS_PumpMouse(window);
}

#endif /* SDL_VIDEO_DRIVER_ORBIS || SDL_VIDEO_DRIVER_PROSPERO */

/* vi: set ts=4 sw=4 expandtab: */
