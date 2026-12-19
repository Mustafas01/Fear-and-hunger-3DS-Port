// Host-side check: destroying a troop member whose HP-0% page kills the
// rest of the troop. Loads converted data from a local fearmap folder.
#include "battle.h"
#include "events.h"
#include "runtime.h"
#include "gamedata.h"
#include "actors.h"
#include "rng.h"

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

// Wait until the party can choose commands, dismissing battle-start events.
static bool waitInput(GameState *s, int frames) {
    for (int f = 0; f < frames; f++) {
        const BattleView *v = battleView();
        // battleStart memsets the view, so activeActor is 0 before the first
        // refresh. Input is ready only once the command menu is actually open.
        if (v && v->menuCount > 0 && v->activeActor >= 0 &&
            !eventsBattleBusy() && !eventsMessageOpen())
            return true;
        // Confirm messages / skip delays, but do not mash the command menu.
        bool ok = eventsMessageOpen() || eventsBattleBusy() ||
                  (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
        if (battleResult() >= 0) return false;
    }
    return false;
}

static bool guardTurn(GameState *s) {
    // Each living actor: Guard is the fourth battle command.
    for (int guard = 0; guard < 2000; guard++) {
        const BattleView *v = battleView();
        if (battleResult() >= 0) return true;
        if (v && v->activeActor >= 0 && !eventsMessageOpen() && !eventsBattleBusy()) {
            // Move cursor to Guard if needed, then confirm.
            if (v->menuCursor < 3) { stepBattle(s, false, true, false, false); continue; }
            if (v->menuCursor > 3) { stepBattle(s, true, false, false, false); continue; }
            stepBattle(s, false, false, true, false);
            continue;
        }
        bool ok = eventsMessageOpen() || (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
        // After the turn, input returns or the fight ends.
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
    printf("troop %d: members %d\n", troopId, battleEnemyCount());
    if (!waitInput(s, 800)) {
        printf("troop %d: never reached input (alive %d result %d busy %d)\n",
               troopId, livingEnemies(), battleResult(), eventsBattleBusy());
        battleFinish();
        return 1;
    }
    printf("troop %d: input ready, alive %d\n", troopId, livingEnemies());

    battleEnemyHp(killIndex, -99999, true);
    printf("troop %d: killed member %d, alive %d\n",
           troopId, killIndex, livingEnemies());

    guardTurn(s);
    // Finish any remaining turn-end events.
    for (int f = 0; f < 2000 && battleResult() < 0; f++) {
        const BattleView *v = battleView();
        if (v && v->menuCount > 0 && v->activeActor >= 0 &&
            !eventsBattleBusy() && !eventsMessageOpen())
            break;
        bool ok = eventsMessageOpen() || (v && v->activeActor < 0);
        stepBattle(s, false, false, ok, false);
    }

    int alive = livingEnemies();
    int result = battleResult();
    printf("troop %d: after turn alive %d result %d busy %d msg %d\n",
           troopId, alive, result, eventsBattleBusy(), eventsMessageOpen());
    bool ok = alive == 0;
    battleFinish();
    return ok ? 0 : 1;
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
    if (!battleLoadData(path)) {
        printf("battle data missing under %s\n", path);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/battle/troop_events.bin", root);
    if (!eventsLoadTroopEvents(path)) {
        printf("troop events missing: %s\n", path);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/common_compiled.bin", root);
    eventsLoadCommon(path);

    int fail = 0;
    fail |= runTroop(&st, 1, 1);

    // Some troops only announce a destroyed head; collapse is a separate
    // torso HP threshold in the troop data. The head itself must still die.
    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataInitParty(path, &st);
    if (!battleStart(&st, 5, true, true) || !waitInput(&st, 800)) fail = 1;
    else {
        battleEnemyHp(1, -99999, true);
        if (livingEnemies() != battleEnemyCount() - 1) {
            printf("troop 5: head did not die\n");
            fail = 1;
        } else printf("troop 5: head died, body stays until torso threshold\n");
        battleFinish();
    }

    runtimeInit(&st);
    snprintf(path, sizeof(path), "%s/", root);
    gamedataInitParty(path, &st);
    fail |= runTroop(&st, 9, 1);

    printf(fail ? "HEAD DESTROY TEST FAILED\n" : "HEAD DESTROY TEST PASSED\n");
    return fail;
}
