#include "tileswap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool tileswapRead(const char *dir, int tilesetId, uint16_t *flags,
                  char names[TILESWAP_SHEETS][64]) {
    if (!dir || !flags || !names || tilesetId < 1) return false;
    char path[256];

    // Read into scratch first so a broken file can't leave half a tileset.
    static uint16_t tmpFlags[TILESWAP_FLAGS];
    char tmpNames[TILESWAP_SHEETS][64];

    snprintf(path, sizeof(path), "%stilesets/tileset_%d.bin", dir, tilesetId);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t raw[2];
    size_t n = 0;
    while (n < TILESWAP_FLAGS && fread(raw, 1, 2, f) == 2)
        tmpFlags[n++] = (uint16_t)(raw[0] | (raw[1] << 8));
    bool extra = fgetc(f) != EOF;
    fclose(f);
    if (n != TILESWAP_FLAGS || extra) return false;

    snprintf(path, sizeof(path), "%stilesets/tileset_%d_sheets.txt", dir, tilesetId);
    f = fopen(path, "r");
    if (!f) return false;
    int got = 0;
    char line[128];
    while (got < TILESWAP_SHEETS && fgets(line, sizeof(line), f)) {
        size_t len = strcspn(line, "\r\n");
        line[len] = '\0';
        if (len >= sizeof(tmpNames[0])) len = sizeof(tmpNames[0]) - 1;
        memcpy(tmpNames[got], line, len);
        tmpNames[got][len] = '\0';
        got++;
    }
    fclose(f);
    if (got != TILESWAP_SHEETS) return false;

    // Every named texture must exist too, or collision would switch while
    // some tiles draw blank.
    for (int i = 0; i < TILESWAP_SHEETS; i++) {
        if (!tmpNames[i][0] || !strcmp(tmpNames[i], "-")) continue;
        snprintf(path, sizeof(path), "%stilesets/%.60s.t3x", dir, tmpNames[i]);
        f = fopen(path, "rb");
        if (!f) return false;
        fclose(f);
    }

    memcpy(flags, tmpFlags, sizeof(tmpFlags));
    memcpy(names, tmpNames, sizeof(tmpNames));
    return true;
}
