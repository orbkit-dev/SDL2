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

/* What the console's sound and pad drivers (src/audio/orbis, src/joystick/orbis) need on the PlayStation 4 and the
 * PlayStation 5: the names that the drivers use, over orbsdk's declarations. The structures and the constants are
 * measured, or work on both consoles, except where a comment says otherwise. */

#ifndef SDL_orbis_sce_h_
#define SDL_orbis_sce_h_

#include <stdint.h>

#include <orbabi/libSceAudioOut.h>
#include <orbabi/libScePad.h>
#include <orbabi/libSceUserService.h>

/* ------------------------------------------------------------------ users */
#define ORBIS_USER_SERVICE_MAX_LOGIN_USERS           4
#define ORBIS_USER_SERVICE_USER_ID_SYSTEM            0xFF
#define ORBIS_USER_SERVICE_USER_ID_INVALID           (-1)
#define ORBIS_KERNEL_PRIO_FIFO_LOWEST                767
#define ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED 0x80960003

typedef struct
{
    int32_t priority;
} OrbisUserServiceInitializeParams;
typedef struct
{
    int32_t userId[ORBIS_USER_SERVICE_MAX_LOGIN_USERS];
} OrbisUserServiceLoginUserIdList;
#define sceUserServiceInitialize(params)       sceUserServiceInitialize(&(params)->priority)
#define sceUserServiceGetLoginUserIdList(list) sceUserServiceGetLoginUserIdList((list)->userId)

/* ------------------------------------------------------------------ sound */
#define ORBIS_AUDIO_OUT_PORT_TYPE_MAIN          0
#define ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO 1
/* Not seen on a PlayStation 5. */
#define ORBIS_AUDIO_OUT_ERROR_PORT_FULL    0x80260005
#define ORBIS_AUDIO_OUT_ERROR_ALREADY_INIT 0x8026000E

/* ------------------------------------------------------------------ pad */
#define ORBIS_PAD_PORT_TYPE_STANDARD 0
/* Not seen on a PlayStation 5. */
#define ORBIS_PAD_ERROR_ALREADY_OPENED 0x80920004

#define ORBIS_PAD_BUTTON_L3        0x000002
#define ORBIS_PAD_BUTTON_R3        0x000004
#define ORBIS_PAD_BUTTON_OPTIONS   0x000008
#define ORBIS_PAD_BUTTON_UP        0x000010
#define ORBIS_PAD_BUTTON_RIGHT     0x000020
#define ORBIS_PAD_BUTTON_DOWN      0x000040
#define ORBIS_PAD_BUTTON_LEFT      0x000080
#define ORBIS_PAD_BUTTON_L2        0x000100
#define ORBIS_PAD_BUTTON_R2        0x000200
#define ORBIS_PAD_BUTTON_L1        0x000400
#define ORBIS_PAD_BUTTON_R1        0x000800
#define ORBIS_PAD_BUTTON_TRIANGLE  0x001000
#define ORBIS_PAD_BUTTON_CIRCLE    0x002000
#define ORBIS_PAD_BUTTON_CROSS     0x004000
#define ORBIS_PAD_BUTTON_SQUARE    0x008000
#define ORBIS_PAD_BUTTON_TOUCH_PAD 0x100000

/* scePadReadState writes 120 bytes. */
typedef struct
{
    uint32_t buttons;
    struct
    {
        uint8_t x, y;
    } leftStick, rightStick;
    struct
    {
        uint8_t l2, r2;
    } analogButtons;
    uint8_t unused0a[0x42];
    uint8_t connected;
    uint8_t unused4d[0x2b];
} OrbisPadData;
SDL_COMPILE_TIME_ASSERT(OrbisPadData_size, sizeof(OrbisPadData) == 120);
SDL_COMPILE_TIME_ASSERT(OrbisPadData_connected, offsetof(OrbisPadData, connected) == 0x4c);

typedef struct
{
    uint8_t lgMotor, smMotor;
} OrbisPadVibeParam;
typedef struct
{
    uint8_t r, g, b, a;
} OrbisPadColor;
#define scePadOpen(user, type, index, param) scePadOpen(user, type, index)
#define scePadReadState(handle, data)        scePadReadState(handle, (void *)(data))
#define scePadSetVibration(handle, vibe)     scePadSetVibration(handle, &(vibe)->lgMotor)
#define scePadSetLightBar(handle, color)     scePadSetLightBar(handle, &(color)->r)

#endif /* SDL_orbis_sce_h_ */

/* vi: set ts=4 sw=4 expandtab: */
