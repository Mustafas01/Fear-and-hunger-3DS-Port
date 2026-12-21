/* Host unit test for MV parity batch 2:
 * - Field Menu Skills & Status helpers (battleActorSkills, battleSkillInfo,
 *   battleStateName, battleFieldSkillUse: occasion, MP cost, healing, state cure)
 * - Change Save Access (134)
 * - Change Nickname (324)
 * - Set Weather Effect (236) with interpolation
 * - Scroll Map (204) directional pixel offset
 * All fixtures are synthetic. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "runtime.h"
#include "actors.h"
#include "battle.h"
#include "events.h"

static void put16(FILE *f, uint16_t v) {
    uint8_t b[2] = { (uint8_t)(v & 0xff), (uint8_t)(v >> 8) };
    fwrite(b, 1, 2, f);
}
static void put32(FILE *f, uint32_t v) {
    uint8_t b[4] = {
        (uint8_t)(v & 0xff), (uint8_t)((v >> 8) & 0xff),
        (uint8_t)((v >> 16) & 0xff), (uint8_t)(v >> 24)
    };
    fwrite(b, 1, 4, f);
}

typedef struct { uint16_t code; int16_t indent; const char *params; } CmdSpec;

static void writeFhec(const char *path, uint16_t mapId, const CmdSpec *cmds, int nCmds) {
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    fwrite("FHEC", 1, 4, f);
    put16(f, 1); put16(f, mapId); put32(f, 1);
    put16(f, 1); put16(f, 5); put16(f, 5); put16(f, 1);
    const char *cond = "{\"trigger\":3}";
    put16(f, 0); put16(f, (uint16_t)nCmds); put32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    for (int i = 0; i < nCmds; i++) {
        put16(f, cmds[i].code);
        put16(f, (uint16_t)cmds[i].indent);
        put32(f, (uint32_t)strlen(cmds[i].params));
        fwrite(cmds[i].params, 1, strlen(cmds[i].params), f);
    }
    fclose(f);
}

int main(void) {
    const char *dir = "/tmp/fh_parity2_test/";
    const char *bdir = "/tmp/fh_parity2_test/battle/";
    mkdir(dir, 0755);
    mkdir(bdir, 0755);

    /* Minimal synthetic battle DB: 2 skills (10=MenuHeal, 11=BattleSlash) + 1 state (4=Poison). */
    {
        FILE *f = fopen("/tmp/fh_parity2_test/battle/skills.txt", "w");
        assert(f);
        /* id|mpCost|tpCost|stype|scope|occasion|hitType|success|dmgType|element|variance|critical|effects|formula|message|name */
        fprintf(f, "10\t5\t0\t1\t7\t0\t0\t100\t3\t0\t0\t0\t11:0:0:25;22:4:1:0\t20\tcasts heal\tHeal\n");
        fprintf(f, "11\t2\t0\t1\t1\t1\t1\t100\t1\t0\t0\t0\t-\t15\tslashes\tSlash\n");
        fclose(f);

        f = fopen("/tmp/fh_parity2_test/battle/states.txt", "w");
        assert(f);
        fprintf(f, "4\t0\t0\t1\t3\t0\t0\t0\t50\t0\tis poisoned\tis poisoned\tPoison\n");
        fclose(f);

        f = fopen("/tmp/fh_parity2_test/battle/enemies.txt", "w");
        assert(f);
        fprintf(f, "1\t100\t0\t10\t5\t5\t5\t5\t5\t10\t5\t-\t-\t-\tDummy\n");
        fclose(f);

        f = fopen("/tmp/fh_parity2_test/battle/troops.txt", "w");
        assert(f);
        fprintf(f, "1\t1:400:300:0\tDummyTroop\n");
        fclose(f);

        const char *empty[] = { "items.txt", "equips.txt", "actors.txt", "terms.txt" };
        for (int i = 0; i < 4; i++) {
            char p[128];
            snprintf(p, sizeof(p), "%s%s", bdir, empty[i]);
            f = fopen(p, "w");
            assert(f);
            fclose(f);
        }
    }

    assert(battleLoadData(bdir));

    GameState gs;
    runtimeInit(&gs);
    runtimePartyAdd(&gs, 1);
    ActorState *a1 = actorGet(&gs, 1);
    assert(a1 != NULL);
    a1->plus[0] = 100;
    a1->plus[1] = 20;
    a1->hp = 50;
    a1->mp = 10;
    a1->learned[10 >> 3] |= (uint8_t)(1u << (10 & 7));
    a1->learned[11 >> 3] |= (uint8_t)(1u << (11 & 7));
    actorAddState(&gs, 1, 4);

    int ids[8];
    int n = battleActorSkills(&gs, 1, ids, 8);
    assert(n == 2 && ids[0] == 10 && ids[1] == 11);

    const char *sname = NULL;
    int mpC = 0, tpC = 0, occ = 0, scp = 0;
    assert(battleSkillInfo(10, &sname, &mpC, &tpC, &occ, &scp));
    assert(strcmp(sname, "Heal") == 0 && mpC == 5 && occ == 0 && scp == 7);
    assert(battleStateName(4) && strcmp(battleStateName(4), "Poison") == 0);

    /* Battle-only skill rejected in field */
    assert(strstr(battleFieldSkillUse(&gs, 1, 11, 1), "battle") != NULL);
    assert(a1->mp == 10);

    /* Field heal skill deducts MP, heals HP, and cures Poison state 4 */
    (void)battleFieldSkillUse(&gs, 1, 10, 1);
    assert(a1->mp == 5);
    assert(a1->hp > 50);
    assert(!actorHasState(&gs, 1, 4));

    /* Test event opcodes: 134 Save Access, 324 Nickname, 236 Weather, 204 Scroll Map */
    const CmdSpec cmds[] = {
        { 134, 0, "[0]" },
        { 324, 0, "[1,\"Outlander\"]" },
        { 236, 0, "[\"rain\",6,10,false]" },
        { 204, 0, "[6,2,6]" },
        { 214, 0, "[]" },
        /* Break Loop (113) with no enclosing 413 must exit event processing (switch 99 stays OFF) */
        { 113, 0, "[]" },
        { 121, 0, "[99,99,0]" },
        { 0,   0, "[]" },
    };
    const char *evPath = "/tmp/fh_parity2_test/events_compiled.bin";
    writeFhec(evPath, 1, cmds, (int)(sizeof(cmds) / sizeof(cmds[0])));

    eventsReset();
    assert(eventsSaveEnabled());
    assert(eventsLoadMap(evPath));
    eventsCheckAutorun(&gs);
    eventsUpdate(&gs);

    assert(!eventsSaveEnabled());
    assert(strcmp(eventsActorNickname(1), "Outlander") == 0);
    assert(!runtimeGetSwitch(&gs, 99));

    for (int i = 0; i < 20; i++) eventsUpdate(&gs);
    int wt = 0, wp = 0;
    eventsGetWeather(&wt, &wp);
    assert(wt == 1 && wp == 6);

    int ox = 0, oy = 0;
    eventsGetScrollOffset(&ox, &oy);
    assert(ox == 96 && oy == 0);

    eventsReset();
    assert(eventsSaveEnabled());
    eventsGetWeather(&wt, &wp);
    assert(wt == 0 && wp == 0);
    eventsGetScrollOffset(&ox, &oy);
    assert(ox == 0 && oy == 0);

    printf("PARITY2 TEST PASSED\n");
    return 0;
}
