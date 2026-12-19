// Host-side check: destroying a troop member whose HP-0% page collapses
// the rest of the troop. All database rows and names below are invented.
#include "battle.h"
#include "events.h"
#include "runtime.h"
#include "gamedata.h"
#include "actors.h"
#include "rng.h"
#include "head_fixtures.h"

#include <stdio.h>
#include <string.h>

static int livingEnemies(void) {
    int n = 0;
    for (int i = 0; i < battleEnemyCount(); i++) {
        const char *b;
        int x, y;
        bool blink;
        if (battleEnemySprite(i, &b, &x, &y, &blink)) n++;
    }
    return n;
}

static void stepBattle(GameState *s, bool up, bool down, bool ok, bool back) {
    if (eventsMessageOpen())
        eventsMessageInput(false, false, true, false);
    battleInput(up, down, false, false, ok && !eventsMessageOpen(), back);
    battleUpdate(s);
}

static bool waitInput(GameState *s, int frames) {
    for (int f = 0; f < frames; f++) {
        const BattleView *v = battleView();
        if (v && v->menuCount > 0 && v->activeActor >= 0 &&
            !eventsBattleBusy() && !eventsMessageOpen())
            return true;
        bool ok = eventsMessageOpen() || eventsBattleBusy() ||
                  (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
        if (battleResult() >= 0) return false;
    }
    return false;
}

static bool guardTurn(GameState *s) {
    for (int guard = 0; guard < 2000; guard++) {
        const BattleView *v = battleView();
        if (battleResult() >= 0) return true;
        if (v && v->activeActor >= 0 && !eventsMessageOpen() && !eventsBattleBusy()) {
            if (v->menuCursor < 3) { stepBattle(s, false, true, false, false); continue; }
            if (v->menuCursor > 3) { stepBattle(s, true, false, false, false); continue; }
            stepBattle(s, false, false, true, false);
            continue;
        }
        bool ok = eventsMessageOpen() || (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
        if (v && v->activeActor >= 0 && guard > 10 && !eventsBattleBusy())
            return true;
    }
    return battleResult() >= 0;
}

static int runTroop(GameState *s, int troopId, int killIndex) {
    if (!battleStart(s, troopId, true, true)) {
        printf("troop %d: failed to start\n", troopId);
        return 1;
    }
    if (!waitInput(s, 800)) {
        printf("troop %d: never reached input (alive %d result %d busy %d)\n",
               troopId, livingEnemies(), battleResult(), eventsBattleBusy());
        battleFinish();
        return 1;
    }

    battleEnemyHp(killIndex, -99999, true);
    guardTurn(s);
    for (int f = 0; f < 2000 && battleResult() < 0; f++) {
        const BattleView *v = battleView();
        if (v && v->menuCount > 0 && v->activeActor >= 0 &&
            !eventsBattleBusy() && !eventsMessageOpen())
            break;
        bool ok = eventsMessageOpen() || (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
    }

    int alive = livingEnemies();
    bool ok = alive == 0;
    if (!ok)
        printf("troop %d: after head kill alive %d result %d\n",
               troopId, alive, battleResult());
    battleFinish();
    return ok ? 0 : 1;
}

int main(void) {
    const char *root = "/tmp/fh_head";
    char path[256];
    static GameState st;
    int fail = 0;

    fhWriteHeadFixtures(root);
    rngInit();
    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataLoad(path);
    gamedataInitParty(path, &st);
    actorsLoad(path);

    snprintf(path, sizeof(path), "%s/battle/", root);
    if (!battleLoadData(path)) {
        printf("synthetic battle data failed to load\n");
        return 1;
    }
    snprintf(path, sizeof(path), "%s/battle/troop_events.bin", root);
    if (!eventsLoadTroopEvents(path)) {
        printf("synthetic troop events failed to load\n");
        return 1;
    }

    fail |= runTroop(&st, 1, 1);

    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataInitParty(path, &st);
    fail |= runTroop(&st, 2, 1);

    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataInitParty(path, &st);
    if (!battleStart(&st, 5, true, true) || !waitInput(&st, 800)) fail = 1;
    else {
        battleEnemyHp(1, -99999, true);
        if (livingEnemies() != battleEnemyCount() - 1) {
            printf("troop 5: head did not die or body collapsed early\n");
            fail = 1;
        }
        battleFinish();
    }

    // Death-resist state: torso at 0 HP stays visible until the resist drops.
    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataInitParty(path, &st);
    if (!battleStart(&st, 1, true, true) || !waitInput(&st, 800)) fail = 1;
    else {
        battleEnemyState(0, true, 2);
        battleEnemyHp(0, -99999, true);
        if (battleEnemyHasState(0, 1) || livingEnemies() < 2) {
            printf("torso died at 0 HP while death-resist was present\n");
            fail = 1;
        }
        battleEnemyState(0, false, 2);
        if (!battleEnemyHasState(0, 1) || livingEnemies() != 1) {
            printf("torso stayed up after death-resist was removed\n");
            fail = 1;
        }
        battleFinish();
    }

    int pass = 0, total = 0;
    if (!eventsRunSelfTests(&pass, &total) || pass != total) {
        printf("event self-tests %d/%d\n", pass, total);
        fail = 1;
    }
    if (!battleSelfTest()) { printf("battle self-test failed\n"); fail = 1; }

    printf(fail ? "HEAD DESTROY TEST FAILED\n" : "HEAD DESTROY TEST PASSED\n");
    return fail;
}
