// Party followers (216 / 217 and Game_Followers chasing). Synthetic data only.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "events.h"
#include "followers.h"
#include "runtime.h"
#include "script.h"

static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }
static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

static void step(int nx, int ny, int dir) {
    followersLeaderMove(nx, ny, dir, 16);
    for (int i = 0; i < 16; i++) followersUpdate();
}

static void at(int i, int x, int y) {
    float fx, fy;
    int d, w;
    followersPose(i, &fx, &fy, &d, &w);
    if ((int)fx != x || (int)fy != y) {
        printf("follower %d at %d,%d expected %d,%d\n", i, (int)fx, (int)fy, x, y);
        assert(0);
    }
}

int main(void) {
    // Starts stacked on the player; unfolds one tile per step like MV.
    followersSync(5, 5, 0);
    step(6, 5, 2);
    at(0, 5, 5); at(1, 5, 5); at(2, 5, 5);
    step(7, 5, 2);
    at(0, 6, 5); at(1, 5, 5); at(2, 5, 5);
    step(7, 6, 0);
    at(0, 7, 5); at(1, 6, 5); at(2, 5, 5);
    step(7, 7, 0);
    at(0, 7, 6); at(1, 7, 5); at(2, 6, 5);

    // Mid-step pose is interpolated and facing the way it walks.
    followersLeaderMove(7, 8, 0, 16);
    for (int i = 0; i < 8; i++) followersUpdate();
    float fx, fy;
    int d, w;
    assert(followersPose(0, &fx, &fy, &d, &w));
    assert(fx == 7.0f && fy > 6.4f && fy < 6.6f && d == 0);
    for (int i = 0; i < 8; i++) followersUpdate();
    assert(!followersPose(0, NULL, NULL, NULL, NULL));

    // Gather: everyone walks onto the leader tile, one chase step at a time.
    assert(!followersGathered());
    followersGather(16);
    assert(followersGathering());
    for (int i = 0; i < 16 * 8 && !followersGathered(); i++) followersUpdate();
    assert(followersGathered());
    assert(!followersGathering());
    at(0, 7, 8); at(1, 7, 8); at(2, 7, 8);

    // Event commands 216 (hide / show) and 217 (gather request + wait).
    const char *path = "/tmp/fh_followers_test.bin";
    FILE *f = fopen(path, "wb");
    assert(f);
    const char *cond = "{\"trigger\":3}";
    const char *cmds[][2] = { { "216", "[1]" }, { "217", "[]" }, { "121", "[7,7,0]" },
                              { "216", "[0]" }, { "0", "[]" } };
    int n = (int)(sizeof(cmds) / sizeof(cmds[0]));
    fwrite("FHEC", 1, 4, f);
    put16(f, 1); put16(f, 1); put32(f, 1);
    put16(f, 1); put16(f, 0); put16(f, 0); put16(f, 1);
    put16(f, 0); put16(f, (uint16_t)n); put32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    for (int i = 0; i < n; i++) {
        put16(f, (uint16_t)atoi(cmds[i][0]));
        put16(f, 0);
        put32(f, (uint32_t)strlen(cmds[i][1]));
        fwrite(cmds[i][1], 1, strlen(cmds[i][1]), f);
    }
    fclose(f);

    static GameState st;
    runtimeInit(&st);
    eventsReset();
    assert(scriptFollowersVisible());
    assert(eventsLoadMap(path));
    eventsCheckAutorun(&st);
    eventsUpdate(&st);
    assert(!scriptFollowersVisible());
    assert(eventsTakeGatherRequest());
    assert(!eventsTakeGatherRequest());
    followersSync(7, 8, 0);
    followersLeaderMove(8, 8, 2, 16);
    for (int i = 0; i < 16; i++) followersUpdate();
    followersLeaderMove(9, 8, 2, 16);
    for (int i = 0; i < 16; i++) followersUpdate();
    followersGather(16);
    assert(!runtimeGetSwitch(&st, 7));             // still waiting on the gather
    for (int i = 0; i < 16 * 8 && !followersGathered(); i++) {
        followersUpdate();
        eventsUpdate(&st);
    }
    eventsUpdate(&st);
    assert(followersGathered());
    assert(runtimeGetSwitch(&st, 7));
    assert(scriptFollowersVisible());

    // Hidden followers survive a save of the script flags.
    scriptSetFollowersVisible(false);
    FILE *sf = tmpfile();
    assert(sf);
    scriptSaveWrite(sf);
    rewind(sf);
    scriptReset();
    assert(scriptFollowersVisible());
    assert(scriptSaveRead(sf, 2));
    assert(!scriptFollowersVisible());
    fclose(sf);

    printf("FOLLOWERS TEST PASSED\n");
    return 0;
}
