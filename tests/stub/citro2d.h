/* Host syntax-check stubs for citro2d. Not used on device. */
#ifndef FH_STUB_CITRO2D_H
#define FH_STUB_CITRO2D_H

#include <citro3d.h>

#define C2D_DEFAULT_MAX_OBJECTS 4096

typedef struct C2D_SpriteSheet_s *C2D_SpriteSheet;

typedef struct {
    u16 width, height;
    float left, top, right, bottom;
} Tex3DS_SubTexture;

typedef struct {
    C3D_Tex *tex;
    const Tex3DS_SubTexture *subtex;
} C2D_Image;

typedef struct {
    u32 reserved[8];
} C2D_ImageTint;

static inline u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a) {
    return (u32)r | ((u32)g << 8) | ((u32)b << 16) | ((u32)a << 24);
}

bool C2D_Init(size_t maxObjects);
void C2D_Fini(void);
void C2D_Prepare(void);
C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen, gfx3dSide_t side);
void C2D_TargetClear(C3D_RenderTarget *target, u32 color);
void C2D_SceneBegin(C3D_RenderTarget *target);
bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color);
C2D_SpriteSheet C2D_SpriteSheetLoad(const char *filename);
void C2D_SpriteSheetFree(C2D_SpriteSheet sheet);
C2D_Image C2D_SpriteSheetGetImage(C2D_SpriteSheet sheet, size_t index);
void C2D_PlainImageTint(C2D_ImageTint *tint, u32 color, float blend);
void C2D_AlphaImageTint(C2D_ImageTint *tint, float alpha);
bool C2D_DrawImageAt(C2D_Image img, float x, float y, float z,
                     const C2D_ImageTint *tint, float scaleX, float scaleY);

#endif
