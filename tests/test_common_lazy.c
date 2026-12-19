// Host tests for indexed / lazy common-event loading and MV triggers.
// Event ids and switches are invented.
#include "events.h"
#include "runtime.h"
#include "audio.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

static void wr16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }
static void wr32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

static void writeCmd(FILE *f, uint16_t code, const char *params) {
    wr16(f, code);
    wr16(f, 0);
    uint32_t n = (uint32_t)strlen(params);
    wr32(f, n);
    fwrite(params, 1, n, f);
}

static uint32_t writeCommon(FILE *f, uint16_t id, int trigger, int switchId,
                            uint16_t callSwitch) {
    uint32_t start = (uint32_t)ftell(f);
    wr16(f, id); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    char cond[64];
    snprintf(cond, sizeof(cond), "{\"trigger\":%d,\"switchId\":%d}", trigger, switchId);
    wr16(f, 0);
    wr16(f, 3);
    wr32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    char sw[32];
    snprintf(sw, sizeof(sw), "[%u,%u,0]", callSwitch, callSwitch);
    writeCmd(f, 121, sw);          // turn a switch ON
    writeCmd(f, 0, "[]");
    writeCmd(f, 0, "[]");
    return start;
}

int main(void) {
    int fail = 0;
    const char *path = "/tmp/fh_common_lazy.bin";
    FILE *f = fopen(path, "wb");
    fwrite("FHEC", 1, 4, f);
    wr16(f, 1); wr16(f, 0); wr32(f, 4);
    uint32_t off[4], siz[4];
    long starts[4];
    starts[0] = ftell(f); writeCommon(f, 1, 0, 1, 11); siz[0] = (uint32_t)(ftell(f) - starts[0]); off[0] = (uint32_t)starts[0];
    starts[1] = ftell(f); writeCommon(f, 2, 1, 5, 12); siz[1] = (uint32_t)(ftell(f) - starts[1]); off[1] = (uint32_t)starts[1];
    starts[2] = ftell(f); writeCommon(f, 3, 2, 6, 13); siz[2] = (uint32_t)(ftell(f) - starts[2]); off[2] = (uint32_t)starts[2];
    starts[3] = ftell(f); writeCommon(f, 4, 0, 1, 14); siz[3] = (uint32_t)(ftell(f) - starts[3]); off[3] = (uint32_t)starts[3];
    fclose(f);

    // Optional index, same layout export_common.py writes.
    FILE *idx = fopen("/tmp/common_index.bin", "wb");
    fwrite("FHCI", 1, 4, idx);
    wr16(idx, 1); wr16(idx, 4);
    int trig[4] = { 0, 1, 2, 0 };
    int sw[4] = { 1, 5, 6, 1 };
    for (int i = 0; i < 4; i++) {
        wr16(idx, (uint16_t)(i + 1));
        fputc(trig[i], idx); fputc(0, idx);
        wr16(idx, (uint16_t)sw[i]);
        wr32(idx, off[i]); wr32(idx, siz[i]);
    }
    fclose(idx);

    audioInit("/tmp/");
    static GameState st;
    runtimeInit(&st);

    if (!eventsLoadCommon(path)) { printf("scan load failed\n"); return 1; }
    if (eventsCommonCount() != 4) { printf("count %lu\n", (unsigned long)eventsCommonCount()); fail = 1; }
    if (eventsCommonCached() != 0) { printf("boot parsed %lu events\n", (unsigned long)eventsCommonCached()); fail = 1; }

    // Call-only common event 1 via command 117 on a map autorun.
    const char *mapPath = "/tmp/fh_common_map.bin";
    FILE *m = fopen(mapPath, "wb");
    fwrite("FHEC", 1, 4, m);
    wr16(m, 1); wr16(m, 1); wr32(m, 1);
    wr16(m, 1); wr16(m, 0); wr16(m, 0); wr16(m, 1);
    const char *mc = "{\"trigger\":3}";
    wr16(m, 0); wr16(m, 2); wr32(m, (uint32_t)strlen(mc));
    fwrite(mc, 1, strlen(mc), m);
    writeCmd(m, 117, "[1]");
    writeCmd(m, 0, "[]");
    fclose(m);

    eventsReset();
    eventsSetPlayer(0, 0, 0);
    if (!eventsLoadMap(mapPath)) { printf("map load\n"); return 1; }
    eventsCheckAutorun(&st);
    for (int i = 0; i < 20 && eventsBusy(); i++) eventsUpdate(&st);
    if (!runtimeGetSwitch(&st, 11)) { printf("called common event 1 did not run\n"); fail = 1; }
    if (eventsCommonCached() == 0) { printf("call did not cache\n"); fail = 1; }

    // Autorun common event 2 needs switch 5. Use a map with no autorun.
    const char *idleMap = "/tmp/fh_common_idle.bin";
    FILE *im = fopen(idleMap, "wb");
    fwrite("FHEC", 1, 4, im);
    wr16(im, 1); wr16(im, 1); wr32(im, 0);
    fclose(im);

    runtimeInit(&st);
    eventsReset();
    eventsLoadCommon(path);
    eventsLoadMap(idleMap);
    runtimeSetSwitch(&st, 5, true);
    eventsCheckAutorun(&st);
    for (int i = 0; i < 20 && eventsBusy(); i++) eventsUpdate(&st);
    if (!runtimeGetSwitch(&st, 12)) { printf("autorun common event failed\n"); fail = 1; }

    // Parallel common event 3 needs switch 6 and keeps running.
    runtimeInit(&st);
    eventsReset();
    eventsLoadCommon(path);
    runtimeSetSwitch(&st, 6, true);
    for (int i = 0; i < 8; i++) eventsUpdate(&st);
    if (!runtimeGetSwitch(&st, 13)) { printf("parallel common event failed\n"); fail = 1; }

    // Index file path: copy compiled next to common_index.bin
    system("cp /tmp/fh_common_lazy.bin /tmp/common_compiled.bin");
    runtimeInit(&st);
    if (!eventsLoadCommon("/tmp/common_compiled.bin")) { printf("index load failed\n"); fail = 1; }
    if (eventsCommonCount() != 4 || eventsCommonCached() != 0) {
        printf("index boot cached %lu\n", (unsigned long)eventsCommonCached()); fail = 1;
    }
    eventsStartCommon(4);
    for (int i = 0; i < 10; i++) eventsUpdate(&st);
    if (!runtimeGetSwitch(&st, 14)) { printf("indexed call CE 4 failed\n"); fail = 1; }

    int pass = 0, total = 0;
    eventsRunSelfTests(&pass, &total);
    if (pass != total) { printf("self-tests %d/%d\n", pass, total); fail = 1; }

    printf(fail ? "COMMON LAZY TEST FAILED\n" : "COMMON LAZY TEST PASSED\n");
    return fail;
}
