// Change Tileset (282): sidecar reader, event request, save v4. Synthetic data.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "events.h"
#include "runtime.h"
#include "save.h"
#include "tileswap.h"

static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }
static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

static void writeFlags(const char *path, int count) {
    FILE *f = fopen(path, "wb");
    assert(f);
    for (int i = 0; i < count; i++) {
        uint8_t b[2] = { (uint8_t)(i & 0xff), (uint8_t)((i >> 8) | 0x40) };
        fwrite(b, 1, 2, f);
    }
    fclose(f);
}

int main(void) {
    const char *dir = "/tmp/fh_tileswap_test/";
    mkdir("/tmp/fh_tileswap_test", 0755);
    mkdir("/tmp/fh_tileswap_test/tilesets", 0755);

    writeFlags("/tmp/fh_tileswap_test/tilesets/tileset_5.bin", TILESWAP_FLAGS);
    FILE *f = fopen("/tmp/fh_tileswap_test/tilesets/tileset_5_sheets.txt", "w");
    assert(f);
    fprintf(f, "TestA5\r\n-\nTestC\n-\n-\nTestA2\nTestA4\nTestA1\n-\n");
    fclose(f);

    static uint16_t flags[TILESWAP_FLAGS];
    char names[TILESWAP_SHEETS][64];
    const char *tex[] = { "TestA5", "TestC", "TestA2", "TestA4", "TestA1" };
    for (int i = 0; i < 5; i++) {
        char p[128];
        snprintf(p, sizeof(p), "%stilesets/%s.t3x", dir, tex[i]);
        remove(p);
    }
    // A listed texture is missing: refuse the swap.
    assert(!tileswapRead(dir, 5, flags, names));
    for (int i = 0; i < 5; i++) {
        char p[128];
        snprintf(p, sizeof(p), "%stilesets/%s.t3x", dir, tex[i]);
        FILE *t = fopen(p, "wb");
        assert(t);
        fclose(t);
    }
    assert(tileswapRead(dir, 5, flags, names));
    assert(flags[0] == 0x4000 && flags[0x1ff] == (uint16_t)(0x41ff));
    assert(!strcmp(names[0], "TestA5") && !strcmp(names[1], "-"));
    assert(!strcmp(names[7], "TestA1") && !strcmp(names[8], "-"));

    // Missing or truncated files leave the current tileset alone.
    memset(flags, 0xAB, sizeof(flags));
    strcpy(names[0], "Keep");
    assert(!tileswapRead(dir, 9, flags, names));
    writeFlags("/tmp/fh_tileswap_test/tilesets/tileset_6.bin", 100);
    f = fopen("/tmp/fh_tileswap_test/tilesets/tileset_6_sheets.txt", "w");
    fprintf(f, "TestA5\n-\n-\n-\n-\n-\n-\n-\n-\n");
    fclose(f);
    assert(!tileswapRead(dir, 6, flags, names));
    writeFlags("/tmp/fh_tileswap_test/tilesets/tileset_7.bin", TILESWAP_FLAGS);
    f = fopen("/tmp/fh_tileswap_test/tilesets/tileset_7_sheets.txt", "w");
    fprintf(f, "only\nthree\nlines\n");
    fclose(f);
    assert(!tileswapRead(dir, 7, flags, names));
    assert(flags[0] == 0xABAB && !strcmp(names[0], "Keep"));
    assert(!tileswapRead(dir, 0, flags, names));

    // Event 282 hands the id to main once.
    const char *path = "/tmp/fh_tileswap_test/ev.bin";
    f = fopen(path, "wb");
    assert(f);
    const char *cond = "{\"trigger\":3}";
    const char *p0 = "[40]", *p1 = "[]";
    fwrite("FHEC", 1, 4, f);
    put16(f, 1); put16(f, 1); put32(f, 1);
    put16(f, 1); put16(f, 0); put16(f, 0); put16(f, 1);
    put16(f, 0); put16(f, 2); put32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    put16(f, 282); put16(f, 0); put32(f, (uint32_t)strlen(p0)); fwrite(p0, 1, strlen(p0), f);
    put16(f, 0); put16(f, 0); put32(f, (uint32_t)strlen(p1)); fwrite(p1, 1, strlen(p1), f);
    fclose(f);

    static GameState st;
    runtimeInit(&st);
    eventsReset();
    assert(eventsLoadMap(path));
    eventsCheckAutorun(&st);
    eventsUpdate(&st);
    assert(eventsTakeTilesetRequest() == 40);
    assert(eventsTakeTilesetRequest() == 0);

    // Save v4 keeps the active tileset override.
    SaveMeta m = { 3, 4, 5, 0, 80, 70, 40 }, back;
    memset(&back, 0, sizeof(back));
    assert(saveWrite(dir, 1, &st, &m));
    assert(saveRead(dir, 1, &st, &back));
    assert(back.mapId == 3 && back.tilesetId == 40);

    printf("TILESWAP TEST PASSED\n");
    return 0;
}
