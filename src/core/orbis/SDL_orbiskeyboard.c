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

/* The system's on-screen keyboard behind SDL_StartTextInput. The PlayStation 4's behaviour is measured (orbsdk doc-37).
 * The PlayStation 5's structures have the same layout by its library's code. */

#include "SDL_hints.h"
#include "SDL_timer.h"
#include "SDL_orbisinput.h"
#include "../../events/SDL_keyboard_c.h"

#include <orbis_log.h>

/* Declared here because the headers of the two consoles disagree. */
extern int32_t ORBIS_UserServiceInitialize(const int32_t *priority) __asm__("sceUserServiceInitialize");
extern int32_t ORBIS_UserServiceGetInitialUser(int32_t *user) __asm__("sceUserServiceGetInitialUser");
extern int32_t ORBIS_SysmoduleLoadModule(uint32_t id) __asm__("sceSysmoduleLoadModule");
extern int32_t ORBIS_CommonDialogInitialize(void) __asm__("sceCommonDialogInitialize");
extern int32_t ORBIS_ImeDialogInit(const void *param, const void *extended) __asm__("sceImeDialogInit");
extern int32_t ORBIS_ImeDialogGetStatus(void) __asm__("sceImeDialogGetStatus");
extern int32_t ORBIS_ImeDialogGetResult(void *result) __asm__("sceImeDialogGetResult");
extern int32_t ORBIS_ImeDialogForceClose(void) __asm__("sceImeDialogForceClose");
extern int32_t ORBIS_ImeDialogTerm(void) __asm__("sceImeDialogTerm");

#define ORBIS_MODULE_IME        0x0095
#define ORBIS_MODULE_IME_DIALOG 0x0096
#define ORBIS_LOWEST_PRIORITY   767
#define ORBIS_IME_BASIC_LATIN   1
#define ORBIS_DIALOG_RUNNING    1
#define ORBIS_DIALOG_FINISHED   2
#define ORBIS_KEYBOARD_TEXT     64
#define ORBIS_KEYBOARD_PATIENCE 6000 /* ms without a status from the system */

typedef struct
{
    int32_t user;
    int32_t type;
    Uint64 languages; /* 0: not specified */
    int32_t enter_label;
    int32_t input_method;
    void *filter;
    Uint32 option;
    Uint32 max_length;
    Uint16 *text;
    float x, y;
    int32_t horizontal, vertical;
    const Uint16 *placeholder;
    const Uint16 *title;
    Uint8 reserved[16];
} ORBIS_ImeDialogParam;
SDL_COMPILE_TIME_ASSERT(ORBIS_ImeDialogParam, sizeof(ORBIS_ImeDialogParam) == 0x60);

typedef enum
{
    ORBIS_KEYBOARD_CLOSED,
    ORBIS_KEYBOARD_WANTED,
    ORBIS_KEYBOARD_OPEN
} ORBIS_KeyboardState;

static SDL_atomic_t orbis_keyboard_state;
static SDL_atomic_t orbis_keyboard_hide;
static SDL_bool orbis_dialog_ready;
static Uint32 orbis_dialog_answer_at;
/* The system writes here until the dialog is gone. */
static Uint16 orbis_dialog_text[ORBIS_KEYBOARD_TEXT + 1];
static const Uint16 orbis_dialog_empty[1];

static SDL_bool ORBIS_PrepareDialog(void)
{
    const int32_t priority = ORBIS_LOWEST_PRIORITY;
    int32_t ime, dialog, common;

    if (!orbis_dialog_ready) {
        ORBIS_UserServiceInitialize(&priority);
        ime = ORBIS_SysmoduleLoadModule(ORBIS_MODULE_IME);
        dialog = ORBIS_SysmoduleLoadModule(ORBIS_MODULE_IME_DIALOG);
        common = ORBIS_CommonDialogInitialize();
        orbis_log("SDL_ORBIS_KEYBOARD: ime 0x%08x, dialog 0x%08x, common 0x%08x", (unsigned)ime, (unsigned)dialog, (unsigned)common);
        orbis_dialog_ready = (dialog == 0) ? SDL_TRUE : SDL_FALSE;
    }
    return orbis_dialog_ready;
}

static SDL_bool ORBIS_OpenDialog(void)
{
    ORBIS_ImeDialogParam param;
    int32_t rc;

    if (!ORBIS_PrepareDialog()) {
        return SDL_FALSE;
    }
    SDL_zero(param);
    SDL_zeroa(orbis_dialog_text);
    if (ORBIS_UserServiceGetInitialUser(&param.user) < 0) {
        return SDL_FALSE;
    }
    param.type = ORBIS_IME_BASIC_LATIN;
    param.max_length = ORBIS_KEYBOARD_TEXT;
    param.text = orbis_dialog_text;
    param.placeholder = orbis_dialog_empty;
    param.title = orbis_dialog_empty;
    rc = ORBIS_ImeDialogInit(&param, NULL);
    orbis_log("SDL_ORBIS_KEYBOARD: open 0x%08x", (unsigned)rc);
    orbis_dialog_answer_at = SDL_GetTicks();
    return (rc == 0) ? SDL_TRUE : SDL_FALSE;
}

static void ORBIS_SendDialogText(SDL_Window *window)
{
    char *text;

    orbis_dialog_text[ORBIS_KEYBOARD_TEXT] = 0;
    /* The dialog takes the focus, and it gives it back only after its result. */
    SDL_SetKeyboardFocus(window);
    text = SDL_iconv_string("UTF-8", "UTF-16LE", (const char *)orbis_dialog_text, sizeof(orbis_dialog_text));
    if (text) {
        SDL_SendKeyboardText(text);
        SDL_free(text);
    }
    /* Like the enter key of Android's keyboard. */
    SDL_SendKeyboardKey(SDL_PRESSED, SDL_SCANCODE_RETURN);
    SDL_SendKeyboardKey(SDL_RELEASED, SDL_SCANCODE_RETURN);
}

void ORBIS_PumpScreenKeyboard(SDL_Window *window)
{
    const int state = SDL_AtomicGet(&orbis_keyboard_state);
    int32_t result[4] = { 0 };
    int32_t status;

    if (state == ORBIS_KEYBOARD_CLOSED) {
        return;
    }
    if (state == ORBIS_KEYBOARD_WANTED) {
        SDL_AtomicSet(&orbis_keyboard_hide, 0);
        SDL_AtomicSet(&orbis_keyboard_state, ORBIS_OpenDialog() ? ORBIS_KEYBOARD_OPEN : ORBIS_KEYBOARD_CLOSED);
        return;
    }
    if (SDL_AtomicSet(&orbis_keyboard_hide, 0)) {
        ORBIS_ImeDialogForceClose();
        ORBIS_ImeDialogTerm();
        SDL_AtomicSet(&orbis_keyboard_state, ORBIS_KEYBOARD_CLOSED);
        return;
    }

    status = ORBIS_ImeDialogGetStatus();
    if (status == ORBIS_DIALOG_RUNNING) {
        orbis_dialog_answer_at = SDL_GetTicks();
        return;
    }
    /* No status means both "not yet" and "not any more". */
    if (status != ORBIS_DIALOG_FINISHED && SDL_GetTicks() - orbis_dialog_answer_at < ORBIS_KEYBOARD_PATIENCE) {
        return;
    }
    if (status == ORBIS_DIALOG_FINISHED && ORBIS_ImeDialogGetResult(result) == 0 && result[0] == 0) {
        ORBIS_SendDialogText(window);
    }
    orbis_log("SDL_ORBIS_KEYBOARD: closed, status %d, result %d", (int)status, (int)result[0]);
    ORBIS_ImeDialogTerm();
    SDL_AtomicSet(&orbis_keyboard_state, ORBIS_KEYBOARD_CLOSED);
}

static SDL_bool ORBIS_HasScreenKeyboardSupport(_THIS)
{
    return SDL_TRUE;
}

/* The dialog opens at the next SDL_PumpEvents, so any thread can ask for it. */
static void ORBIS_ShowScreenKeyboard(_THIS, SDL_Window *window)
{
    SDL_AtomicCAS(&orbis_keyboard_state, ORBIS_KEYBOARD_CLOSED, ORBIS_KEYBOARD_WANTED);
}

static void ORBIS_HideScreenKeyboard(_THIS, SDL_Window *window)
{
    if (!SDL_AtomicCAS(&orbis_keyboard_state, ORBIS_KEYBOARD_WANTED, ORBIS_KEYBOARD_CLOSED)) {
        SDL_AtomicSet(&orbis_keyboard_hide, 1);
    }
}

static SDL_bool ORBIS_IsScreenKeyboardShown(_THIS, SDL_Window *window)
{
    return (SDL_AtomicGet(&orbis_keyboard_state) != ORBIS_KEYBOARD_CLOSED) ? SDL_TRUE : SDL_FALSE;
}

void ORBIS_InitScreenKeyboard(SDL_VideoDevice *device)
{
    device->HasScreenKeyboardSupport = ORBIS_HasScreenKeyboardSupport;
    device->ShowScreenKeyboard = ORBIS_ShowScreenKeyboard;
    device->HideScreenKeyboard = ORBIS_HideScreenKeyboard;
    device->IsScreenKeyboardShown = ORBIS_IsScreenKeyboardShown;
}

#endif /* SDL_VIDEO_DRIVER_ORBIS || SDL_VIDEO_DRIVER_PROSPERO */

/* vi: set ts=4 sw=4 expandtab: */
