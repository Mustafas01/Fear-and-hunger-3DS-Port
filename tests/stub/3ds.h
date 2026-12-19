/* Host syntax-check stubs for libctru. Not used on device. */
#ifndef FH_STUB_3DS_H
#define FH_STUB_3DS_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

typedef u32 Result;

#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)

typedef enum {
    GFX_TOP = 0,
    GFX_BOTTOM = 1
} gfxScreen_t;

typedef enum {
    GFX_LEFT = 0,
    GFX_RIGHT = 1
} gfx3dSide_t;

typedef enum {
    MEMREGION_ALL = 0,
    MEMREGION_APPLICATION = 1,
    MEMREGION_SYSTEM = 2,
    MEMREGION_BASE = 3
} MemRegion;

enum {
    KEY_A = 1u << 0,
    KEY_B = 1u << 1,
    KEY_SELECT = 1u << 2,
    KEY_START = 1u << 3,
    KEY_DRIGHT = 1u << 4,
    KEY_DLEFT = 1u << 5,
    KEY_DUP = 1u << 6,
    KEY_DDOWN = 1u << 7,
    KEY_R = 1u << 8,
    KEY_L = 1u << 9,
    KEY_X = 1u << 10,
    KEY_Y = 1u << 11,
    KEY_ZL = 1u << 14,
    KEY_ZR = 1u << 15,
    KEY_TOUCH = 1u << 20,
    KEY_CSTICK_RIGHT = 1u << 24,
    KEY_CSTICK_LEFT = 1u << 25,
    KEY_CSTICK_UP = 1u << 26,
    KEY_CSTICK_DOWN = 1u << 27,
    KEY_CPAD_RIGHT = 1u << 28,
    KEY_CPAD_LEFT = 1u << 29,
    KEY_CPAD_UP = 1u << 30,
    KEY_CPAD_DOWN = 1u << 31,
    KEY_UP = KEY_DUP | KEY_CPAD_UP,
    KEY_DOWN = KEY_DDOWN | KEY_CPAD_DOWN,
    KEY_LEFT = KEY_DLEFT | KEY_CPAD_LEFT,
    KEY_RIGHT = KEY_DRIGHT | KEY_CPAD_RIGHT
};

void gfxInitDefault(void);
void gfxExit(void);
bool aptMainLoop(void);
void hidScanInput(void);
u32 hidKeysHeld(void);
u32 hidKeysDown(void);
void osSetSpeedupEnable(bool enable);
u32 osGetMemRegionFree(MemRegion region);
void *linearAlloc(size_t size);
void linearFree(void *mem);
u32 linearSpaceFree(void);

typedef enum {
    SWKBD_TYPE_NORMAL = 0,
    SWKBD_TYPE_QWERTY,
    SWKBD_TYPE_NUMPAD,
    SWKBD_TYPE_WESTERN
} SwkbdType;

typedef enum {
    SWKBD_NOTEMPTY = 0,
    SWKBD_NOTEMPTY_NOTBLANK,
    SWKBD_NOTBLANK_NOTEMPTY,
    SWKBD_ANYTHING
} SwkbdValid;

typedef enum {
    SWKBD_BUTTON_LEFT = 0,
    SWKBD_BUTTON_MIDDLE,
    SWKBD_BUTTON_RIGHT,
    SWKBD_BUTTON_CONFIRM,
    SWKBD_BUTTON_NONE
} SwkbdButton;

typedef struct {
    SwkbdType type;
    int dummy;
} SwkbdState;

void swkbdInit(SwkbdState *swkbd, SwkbdType type, int numButtons, int maxTextLength);
void swkbdSetInitialText(SwkbdState *swkbd, const char *text);
void swkbdSetHintText(SwkbdState *swkbd, const char *text);
void swkbdSetValidation(SwkbdState *swkbd, SwkbdValid validation, u32 features, int maxErrors);
SwkbdButton swkbdInputText(SwkbdState *swkbd, char *buf, size_t bufSize);

typedef enum {
    NDSP_INTERP_POLYPHASE = 0,
    NDSP_INTERP_LINEAR,
    NDSP_INTERP_NONE
} ndspInterpType;

typedef enum {
    NDSP_OUTPUT_MONO = 0,
    NDSP_OUTPUT_STEREO,
    NDSP_OUTPUT_SURROUND
} ndspOutputMode;

#define NDSP_FORMAT_MONO_PCM8    0
#define NDSP_FORMAT_MONO_PCM16   1
#define NDSP_FORMAT_STEREO_PCM8  2
#define NDSP_FORMAT_STEREO_PCM16 3

enum {
    NDSP_WBUF_FREE = 0,
    NDSP_WBUF_QUEUED,
    NDSP_WBUF_PLAYING,
    NDSP_WBUF_DONE
};

typedef struct ndspWaveBuf {
    union {
        s8 *data_pcm8;
        s16 *data_pcm16;
        void *data_vaddr;
    };
    u32 nsamples;
    u8 status;
    u8 padding[3];
    void *next;
} ndspWaveBuf;

Result ndspInit(void);
void ndspExit(void);
void ndspSetOutputMode(ndspOutputMode mode);
void ndspSetOutputCount(int count);
void ndspChnReset(int id);
void ndspChnSetInterp(int id, ndspInterpType type);
void ndspChnSetFormat(int id, u16 format);
void ndspChnSetRate(int id, float rate);
void ndspChnSetMix(int id, float mix[12]);
void ndspChnWaveBufAdd(int id, ndspWaveBuf *buf);
void ndspChnWaveBufClear(int id);
void DSP_FlushDataCache(const void *addr, u32 size);

#endif
