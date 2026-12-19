/* Host unit test for deferred GPU texture frees (pictures.c, charsprites.c,
 * battlegfx.c) and battlegfx linear-memory guards. All fixtures are synthetic. */
#include <3ds.h>
#include <citro2d.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "events.h"
#include "battle.h"
#include "pictures.h"
#include "charsprites.h"
#include "battlegfx.h"

struct C2D_SpriteSheet_s {
    char path[256];
    int freed;
};

static size_t g_linearFree = 16u * 1024u * 1024u;
static int g_loadCount = 0;
static int g_freeCount = 0;
static int g_liveCount = 0;
static bool g_inDraw = false;
static int g_freesDuringDraw = 0;

static C3D_Tex g_dummyTex = { 256, 256, {0} };
static Tex3DS_SubTexture g_dummySub = { 128, 128, 0.0f, 1.0f, 0.5f, 0.5f };

u32 linearSpaceFree(void) {
    return (u32)g_linearFree;
}

C2D_SpriteSheet C2D_SpriteSheetLoad(const char *filename) {
    struct C2D_SpriteSheet_s *s = calloc(1, sizeof(*s));
    assert(s != NULL);
    snprintf(s->path, sizeof(s->path), "%s", filename ? filename : "");
    g_loadCount++;
    g_liveCount++;
    if (g_linearFree >= 512u * 1024u) g_linearFree -= 512u * 1024u;
    return s;
}

void C2D_SpriteSheetFree(C2D_SpriteSheet sheet) {
    if (!sheet) return;
    assert(!sheet->freed);
    if (g_inDraw) g_freesDuringDraw++;
    sheet->freed = 1;
    g_freeCount++;
    g_liveCount--;
    g_linearFree += 512u * 1024u;
    free(sheet);
}

C2D_Image C2D_SpriteSheetGetImage(C2D_SpriteSheet sheet, size_t index) {
    (void)sheet;
    (void)index;
    C2D_Image im = { &g_dummyTex, &g_dummySub };
    return im;
}

void C2D_PlainImageTint(C2D_ImageTint *tint, u32 color, float blend) {
    (void)color; (void)blend;
    memset(tint, 0, sizeof(*tint));
}

void C2D_AlphaImageTint(C2D_ImageTint *tint, float alpha) {
    (void)alpha;
    memset(tint, 0, sizeof(*tint));
}

bool C2D_DrawImageAt(C2D_Image img, float x, float y, float z,
                     const C2D_ImageTint *tint, float scaleX, float scaleY) {
    (void)img; (void)x; (void)y; (void)z; (void)tint; (void)scaleX; (void)scaleY;
    return true;
}

/* Mock picture & battle state */
static EventPicture g_pics[FH_MAX_PICTURES + 1];

const EventPicture *eventsGetPicture(int id) {
    if (id < 1 || id > FH_MAX_PICTURES) return NULL;
    return g_pics[id].name[0] ? &g_pics[id] : NULL;
}

static const char *g_back1 = "bg1";
static const char *g_back2 = "bg2";
static int g_enemyCount = 4;

void battleBackNames(const char **back1, const char **back2) {
    *back1 = g_back1;
    *back2 = g_back2;
}

int battleEnemyCount(void) { return g_enemyCount; }

bool battleEnemySprite(int i, const char **battler, int *x, int *y, bool *blink) {
    static const char *names[4] = { "enemy0", "enemy1", "enemy2", "enemy3" };
    if (i < 0 || i >= g_enemyCount) return false;
    *battler = names[i % 4];
    *x = 200 + i * 80;
    *y = 400;
    *blink = false;
    return true;
}

static void writeIndex(const char *dir, const char *content) {
    char path[256];
    snprintf(path, sizeof(path), "%sindex.txt", dir);
    FILE *f = fopen(path, "w");
    assert(f != NULL);
    fputs(content, f);
    fclose(f);
}

int main(void) {
    const char *base = "/tmp/fh_texguard_test";
    const char *picDir = "/tmp/fh_texguard_test/pictures/";
    const char *chrDir = "/tmp/fh_texguard_test/characters/";
    const char *batDir = "/tmp/fh_texguard_test/battle/";
    mkdir(base, 0755);
    mkdir(picDir, 0755);
    mkdir(chrDir, 0755);
    mkdir(batDir, 0755);

    /* Create synthetic index files */
    char buf[4096];
    size_t pos = 0;
    for (int i = 0; i < 16; i++)
        pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "pic%02d 400 240\n", i);
    writeIndex(picDir, buf);

    pos = 0;
    for (int i = 0; i < 24; i++)
        pos += (size_t)snprintf(buf + pos, sizeof(buf) - pos, "chr%02d 144 192 1 0\n", i);
    writeIndex(chrDir, buf);

    assert(picturesInit(picDir));
    assert(charspritesInit(chrDir));
    battlegfxInit(batDir);

    /* 1. Force >CACHE_SIZE (10) picture loads in a single draw frame ->
     *    evictions must NOT call C2D_SpriteSheetFree() during draw! */
    memset(g_pics, 0, sizeof(g_pics));
    for (int i = 1; i <= 14; i++) {
        snprintf(g_pics[i].name, sizeof(g_pics[i].name), "pic%02d", i - 1);
        g_pics[i].opacity = 255.0f;
        g_pics[i].scaleX = 100.0f;
        g_pics[i].scaleY = 100.0f;
    }

    g_inDraw = true;
    picturesDraw(0, 0, 5, 5, 20, 20);
    g_inDraw = false;
    assert(g_freesDuringDraw == 0);
    assert(g_freeCount == 0);

    /* End frame 1: pendingCur moves to pendingPrev; still 0 frees so PICA200
     * can finish rasterizing frame 1 safely. */
    picturesEndFrame();
    assert(g_freeCount == 0);

    /* End frame 2: pendingPrev is now guaranteed 1 full SYNCDRAW old -> freed! */
    picturesEndFrame();
    assert(g_freeCount == 4);

    /* 2. Force >CACHE (16) charsprite loads in one frame -> 0 frees in draw,
     *    freed only after 2 EndFrame() cycles. */
    int freesBefore = g_freeCount;
    g_inDraw = true;
    for (int i = 0; i < 20; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "chr%02d", i);
        charspritesDraw(nm, 0, 0, 1, 0.0f, 0.0f, 24);
    }
    g_inDraw = false;
    assert(g_freesDuringDraw == 0);
    assert(g_freeCount == freesBefore);

    charspritesEndFrame();
    assert(g_freeCount == freesBefore);
    charspritesEndFrame();
    assert(g_freeCount == freesBefore + 4);

    /* 3. battlegfxPrepare trims old picture/charsprite caches when linear RAM
     *    is below 4 MB, and battlegfxRelease defers frees across 2 frames. */
    picturesEndFrame();
    charspritesEndFrame();
    g_linearFree = 3u * 1024u * 1024u;
    int freesBeforeBattle = g_freeCount;
    battlegfxPrepare();
    /* Old cached sheets should have been trimmed to restore linear RAM. */
    assert(g_freeCount > freesBeforeBattle);

    int freesAfterPrepare = g_freeCount;
    battlegfxRelease();
    assert(g_freeCount == freesAfterPrepare); /* deferred, not freed yet */
    battlegfxEndFrame();
    assert(g_freeCount == freesAfterPrepare); /* 1st end-frame: still in prev */
    battlegfxEndFrame();
    assert(g_freeCount > freesAfterPrepare);  /* 2nd end-frame: retired! */

    /* 4. Hard floor guard: when linear RAM is critically low (< 1.5 MB) and
     *    nothing remains to trim, battlegfxPrepare skips loading instead of
     *    risking an OOM crash. */
    picturesExit();
    charspritesExit();
    battlegfxExit();
    assert(g_liveCount == 0);

    assert(picturesInit(picDir));
    assert(charspritesInit(chrDir));
    g_linearFree = 512u * 1024u; /* below 1.5 MB hard floor */
    int loadsBeforeFloor = g_loadCount;
    battlegfxPrepare();
    assert(g_loadCount == loadsBeforeFloor);

    /* Clean shutdown frees everything with zero leaks. */
    battlegfxExit();
    picturesExit();
    charspritesExit();
    assert(g_liveCount == 0);

    printf("TEXGUARD TEST PASSED\n");
    return 0;
}
