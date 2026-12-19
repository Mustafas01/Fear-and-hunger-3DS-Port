// TerraxLighting sidecar: darkness from event Light/Fire notes.
#include "lights.h"
#include "script.h"
#include "events.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIGHTS_MAX 256

typedef struct {
    uint16_t eventId;
    int16_t x, y;
    int radius;          // MV pixels
    uint8_t brightness;
    uint8_t switchId;
    uint8_t fire;
} LightSrc;

static LightSrc s_src[LIGHTS_MAX];
static int s_n;
static bool s_dark;
static int s_playerRadius = 300;
static char s_kill = 'C';

void lightsReset(void) {
    s_n = 0;
    s_dark = false;
    s_playerRadius = 300;
    s_kill = 'C';
}

bool lightsLoad(const char *mapDir) {
    lightsReset();
    if (!mapDir) return false;
    char path[256];
    snprintf(path, sizeof(path), "%slights.txt", mapDir);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[128];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (!strncmp(line, "dark ", 5)) { s_dark = atoi(line + 5) != 0; continue; }
        if (!strncmp(line, "player ", 7)) { s_playerRadius = atoi(line + 7); continue; }
        if (!strncmp(line, "kill ", 5)) {
            char k = line[5];
            s_kill = (k >= 'A' && k <= 'D') ? k : 0;
            continue;
        }
        if (s_n >= LIGHTS_MAX) continue;
        LightSrc *L = &s_src[s_n];
        int fire = 0, sw = 0, bright = 0, radius = 0, r = 0, g = 0, b = 0, x = 0, y = 0, id = 0;
        if (sscanf(line, "%d %d %d %d %d %d %d %d %d %d",
                   &id, &x, &y, &radius, &r, &g, &b, &bright, &sw, &fire) < 5)
            continue;
        L->eventId = (uint16_t)id;
        L->x = (int16_t)x;
        L->y = (int16_t)y;
        L->radius = radius;
        L->brightness = (uint8_t)bright;
        L->switchId = (uint8_t)sw;
        L->fire = (uint8_t)fire;
        s_n++;
        (void)r; (void)g; (void)b;
    }
    fclose(f);
    if (s_n) s_dark = true;
    return true;
}

bool lightsMapDark(void) {
    return s_dark && scriptLightingActive();
}

// MV tiles are 48px; this port draws 24px tiles, so radii are halved.
static float radiusTiles(int mvPixels) {
    if (mvPixels < 0) mvPixels = 0;
    return (float)mvPixels / 48.0f;
}

static float dist(float ax, float ay, float bx, float by) {
    float dx = ax - bx, dy = ay - by;
    return sqrtf(dx * dx + dy * dy);
}

int lightsDarknessAt(float tileX, float tileY, const GameState *s, uint16_t mapId,
                     float playerX, float playerY) {
    if (!lightsMapDark()) return 0;

    int playerR = scriptPlayerLightRadius();
    if (playerR <= 0) playerR = s_playerRadius;
    if (scriptFlashlightOn() && scriptFlashlightRadius() > playerR)
        playerR = scriptFlashlightRadius();

    float best = dist(tileX, tileY, playerX, playerY) / (radiusTiles(playerR) + 0.01f);

    for (int i = 0; i < s_n; i++) {
        const LightSrc *L = &s_src[i];
        if (L->switchId && !scriptLightSwitchOn(L->switchId)) continue;
        if (s_kill && s && runtimeGetSelfSwitch(s, mapId, L->eventId, s_kill - 'A'))
            continue;
        float lx = L->x, ly = L->y;
        int ex, ey;
        if (eventsEventTile(L->eventId, &ex, &ey)) {
            lx = (float)ex;
            ly = (float)ey;
        }
        float rad = radiusTiles(L->radius);
        if (L->brightness > 0) rad *= 1.0f + L->brightness / 200.0f;
        float t = dist(tileX, tileY, lx + 0.5f, ly + 0.5f) / (rad + 0.01f);
        if (t < best) best = t;
    }

    int dark;
    if (best <= 0.55f) dark = 0;
    else if (best >= 1.15f) dark = 200;
    else dark = (int)((best - 0.55f) / 0.60f * 200.0f);
    dark += scriptFilterDarken();
    if (dark > 230) dark = 230;
    return dark;
}
