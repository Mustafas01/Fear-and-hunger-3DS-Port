// Invented map event: Set Move Route on the player, two steps down, then a switch.
#include "events.h"
#include "runtime.h"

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

static bool alwaysPass(int x, int y, int dir) {
    (void)x; (void)y; (void)dir;
    return true;
}

static int runRoute(const char *path, const char *routeParams) {
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fwrite("FHEC", 1, 4, f);
    wr16(f, 1);          // version
    wr16(f, 1);          // map id
    wr32(f, 1);          // one event
    wr16(f, 1); wr16(f, 0); wr16(f, 0); wr16(f, 1);  // id, x, y, pages
    const char *cond = "{\"trigger\":3}";
    wr16(f, 0);
    wr16(f, 3);          // commands
    wr32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    writeCmd(f, 205, routeParams);
    writeCmd(f, 121, "[5,5,0]");   // switch 5 on after the route
    writeCmd(f, 0, "[]");
    fclose(f);

    static GameState st;
    runtimeInit(&st);
    eventsReset();
    eventsSetPassability(alwaysPass);
    eventsSetPlayer(3, 3, 0);
    if (!eventsLoadMap(path)) { printf("load failed\n"); return 1; }
    eventsCheckAutorun(&st);

    int x = 3, y = 3, dir = 0;
    for (int i = 0; i < 400 && eventsBusy(); i++) {
        eventsSetPlayer(x, y, dir);
        eventsUpdate(&st);
        eventsPullPlayer(&x, &y, &dir);
    }
    eventsPullPlayer(&x, &y, &dir);

    int fail = 0;
    if (y != 5) { printf("player y %d, expected 5\n", y); fail = 1; }
    if (!runtimeGetSwitch(&st, 4)) { printf("route switch 4 not set\n"); fail = 1; }
    if (!runtimeGetSwitch(&st, 5)) { printf("event did not resume after route\n"); fail = 1; }
    return fail;
}

int main(void) {
    int fail = 0;
    // Raw RPG Maker object form used by common events.
    fail |= runRoute("/tmp/fh_route_events.bin",
                     "[-1,{\"list\":[{\"code\":1},{\"code\":1},{\"code\":27,\"parameters\":[4]},{\"code\":0}],\"repeat\":false,\"skippable\":false,\"wait\":true}]");
    // Flattened map-event form: character, repeat, skip, wait, route string.
    fail |= runRoute("/tmp/fh_route_flat.bin",
                     "[-1,false,false,true,\"1:0:0;1:0:0;27:4:0\"]");
    printf(fail ? "PLAYER ROUTE TEST FAILED\n" : "PLAYER ROUTE TEST PASSED\n");
    return fail;
}
