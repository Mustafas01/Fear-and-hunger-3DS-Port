// Scan invented troops: destroy the member watched by each HP-0% wipe page
// and fail if a collapse page leaves living members. No game data is loaded.
#include "battle.h"
#include "events.h"
#include "runtime.h"
#include "gamedata.h"
#include "actors.h"
#include "rng.h"
#include "head_fixtures.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

static int livingEnemies(void) {
    int n = 0;
    for (int i = 0; i < battleEnemyCount(); i++) {
        const char *b; int x, y; bool blink;
        if (battleEnemySprite(i, &b, &x, &y, &blink)) n++;
    }
    return n;
}

static void stepBattle(GameState *s, bool ok) {
    if (eventsMessageOpen())
        eventsMessageInput(false, false, true, false);
    battleInput(false, false, false, false, ok && !eventsMessageOpen(), false);
    battleUpdate(s);
}

static bool waitInput(GameState *s) {
    for (int f = 0; f < 1200; f++) {
        const BattleView *v = battleView();
        if (v && v->menuCount > 0 && v->activeActor >= 0 &&
            !eventsBattleBusy() && !eventsMessageOpen())
            return true;
        bool ok = eventsMessageOpen() || eventsBattleBusy() ||
                  (v && v->menuCount == 0);
        stepBattle(s, ok);
        if (battleResult() >= 0) return false;
    }
    return false;
}

static void stepDir(GameState *s, bool up, bool down, bool ok) {
    if (eventsMessageOpen())
        eventsMessageInput(false, false, true, false);
    battleInput(up, down, false, false, ok && !eventsMessageOpen(), false);
    battleUpdate(s);
}

static void finishTurn(GameState *s) {
    bool leftInput = false;
    for (int f = 0; f < 4000 && battleResult() < 0; f++) {
        const BattleView *v = battleView();
        bool menu = v && v->menuCount > 0 && v->activeActor >= 0 &&
                    !eventsBattleBusy() && !eventsMessageOpen();
        if (menu && leftInput) return;
        if (menu) {
            leftInput = false;
            if (v->menuCursor < 3) { stepDir(s, false, true, false); continue; }
            if (v->menuCursor > 3) { stepDir(s, true, false, false); continue; }
            stepDir(s, false, false, true);
            continue;
        }
        leftInput = true;
        bool ok = eventsMessageOpen() || (v && v->menuCount == 0);
        stepBattle(s, ok);
    }
}

static int wipeIndex(int troopId) {
    int n = eventsTroopPages(troopId);
    for (int p = 0; p < n; p++) {
        TroopPageCond c;
        if (!eventsTroopPage(troopId, p, &c) || c.empty) continue;
        if (c.enemyValid && c.enemyHp == 0) return c.enemyIndex;
    }
    return -1;
}

int main(void) {
    const char *root = "/tmp/fh_head";
    char path[256];
    static GameState st;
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
    if (!eventsLoadTroopEvents(path)) return 1;

    int checked = 0, collapsed = 0, stayed = 0, nostart = 0;
    for (int tid = 1; tid <= 8; tid++) {
        int idx = wipeIndex(tid);
        if (idx < 0) continue;
        runtimeInit(&st);
        snprintf(path, sizeof(path), "%s/", root);
        gamedataInitParty(path, &st);
        if (!battleStart(&st, tid, true, true)) { nostart++; continue; }
        if (!waitInput(&st)) {
            battleFinish();
            continue;
        }
        int before = livingEnemies();
        if (idx >= battleEnemyCount()) { battleFinish(); continue; }
        battleEnemyHp(idx, -99999, true);
        finishTurn(&st);
        int after = livingEnemies();
        int result = battleResult();
        checked++;
        // Troop 5 is the announce-only fixture: the body is allowed to stay.
        if (tid == 5) {
            if (after == 0) {
                printf("troop 5 collapsed unexpectedly\n");
                stayed++;
            }
        } else if (after == 0 || result == 0) {
            collapsed++;
        } else {
            stayed++;
            printf("troop %d member %d alive %d -> %d result %d startAlive %d\n",
                   tid, idx, before, after, result, before);
        }
        battleFinish();
    }
    printf("checked %d collapsed %d stayed %d nostart %d\n",
           checked, collapsed, stayed, nostart);
    if (checked < 2 || collapsed < 2 || stayed) {
        printf("HEAD SCAN TEST FAILED\n");
        return 1;
    }
    printf("HEAD SCAN TEST PASSED\n");
    return 0;
}
