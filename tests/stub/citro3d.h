/* Host syntax-check stubs for citro3d. Not used on device. */
#ifndef FH_STUB_CITRO3D_H
#define FH_STUB_CITRO3D_H

#include <3ds.h>

#define C3D_DEFAULT_CMDBUF_SIZE 0x40000

enum {
    C3D_FRAME_SYNCDRAW = 1
};

typedef struct {
    u16 width, height;
    u16 pad[6];
} C3D_Tex;

typedef struct C3D_RenderTarget C3D_RenderTarget;

bool C3D_Init(size_t cmdBufSize);
void C3D_Fini(void);
bool C3D_FrameBegin(u8 flags);
void C3D_FrameEnd(u8 flags);

#endif
