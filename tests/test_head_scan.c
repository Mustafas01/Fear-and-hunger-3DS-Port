// Scan every troop: destroy the member watched by each HP-0% wipe page
// and report troops that still have living members afterwards.
#include "battle.h"
#include "events.h"
#include "runtime.h"
#include "gamedata.h"
#include "actors.h"
#include "rng.h"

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

// Play one guarded turn, then wait until the next command menu or battle end.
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

// Read troop_events.bin and return the enemy index of the first HP-0 page
// that also deals a large HP hit or adds death. -1 if none.
static int wipeIndex(int troopId) {
    // The engine already parsed pages; re-read conditions through the API.
    int n = eventsTroopPages(troopId);
    for (int p = 0; p < n; p++) {
        TroopPageCond c;
        if (!eventsTroopPage(troopId, p, &c) || c.empty) continue;
        if (c.enemyValid && c.enemyHp == 0) return c.enemyIndex;
    }
    return -1;
}

int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : "sdmc/3ds/fearmap";
    char path[256];
    static GameState st;
    rngInit();
    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataLoad(path);
    gamedataInitParty(path, &st);
    actorsLoad(path);
    snprintf(path, sizeof(path), "%s/battle/", root);
    if (!battleLoadData(path)) return 1;
    snprintf(path, sizeof(path), "%s/battle/troop_events.bin", root);
    if (!eventsLoadTroopEvents(path)) return 1;
    snprintf(path, sizeof(path), "%s/common_compiled.bin", root);
    eventsLoadCommon(path);

    int checked = 0, collapsed = 0, stayed = 0, nostart = 0;
    for (int tid = 1; tid <= 220; tid++) {
        int idx = wipeIndex(tid);
        if (idx < 0) continue;
        runtimeInit(&st);
        snprintf(path, sizeof(path), "%s/", root);
        gamedataInitParty(path, &st);
        if (!battleStart(&st, tid, true, true)) { nostart++; continue; }
        if (!waitInput(&st)) {
            // Fight ended during start events.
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
        if (after == 0 || result == 0) collapsed++;
        else {
            stayed++;
            printf("troop %d member %d alive %d -> %d result %d startAlive %d\n",
                   tid, idx, before, after, result, before);
        }
        battleFinish();
    }
    printf("checked %d collapsed %d stayed %d nostart %d\n",
           checked, collapsed, stayed, nostart);
    return stayed ? 1 : 0;
}
