/* Host unit test for MV parity batch 1:
 * - Actor conditional branches (111 sub 4: class, skill, weapon, armor)
 * - Timer (124) + Timer conditional branch (111 sub 3)
 * - Change Transparency (211), Change Menu Access (135), Change Battle Back (283)
 * - Fadeout/Fadein (221/222), Flash Screen (224), Shake Screen (225)
 * - Show Animation (212/337) consuming animations.txt
 * Optional argv[1]: fearmap dir whose battle/animations.txt was produced by
 * export_animations.py from a synthetic Animations.json (Python → C contract).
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
#include "audio.h"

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
    put16(f, 1); put16(f, mapId); put32(f, 1);      /* 1 event */
    put16(f, 1); put16(f, 5); put16(f, 5); put16(f, 1); /* id=1, (5,5), 1 page */
    const char *cond = "{\"trigger\":3}";         /* autorun */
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

static void withSlash(const char *dir, char *out, size_t n) {
    size_t len = dir ? strlen(dir) : 0;
    if (!dir || !len) {
        out[0] = '\0';
        return;
    }
    if (dir[len - 1] == '/') snprintf(out, n, "%s", dir);
    else snprintf(out, n, "%s/", dir);
}

/* Load export_animations.py output and play animation 7 through code 212. */
static int runAnimContract(const char *dir) {
    char base[256];
    withSlash(dir, base, sizeof(base));
    assert(base[0] != '\0');

    GameState gs;
    runtimeInit(&gs);
    runtimePartyAdd(&gs, 1);
    audioInit(base);

    if (!eventsLoadAnimations(base)) {
        fprintf(stderr, "eventsLoadAnimations failed for %sbattle/animations.txt\n", base);
        return 1;
    }

    const CmdSpec cmds[] = {
        { 212, 0, "[-1,7,false]" },
        { 0,   0, "[]" },
    };
    const char *evPath = "/tmp/fh_parity_contract.bin";
    writeFhec(evPath, 1, cmds, (int)(sizeof(cmds) / sizeof(cmds[0])));

    eventsReset();
    assert(eventsLoadMap(evPath));
    eventsCheckAutorun(&gs);
    eventsUpdate(&gs);

    if (audioLastSeCount() < 1) {
        fprintf(stderr, "animation 7 did not play the exported SE cue\n");
        return 1;
    }

    int fr = 0, fg = 0, fb = 0, fa = 0;
    if (!eventsGetFlash(&fr, &fg, &fb, &fa) ||
        fr != 255 || fg != 40 || fb != 40 || fa <= 0) {
        fprintf(stderr, "animation 7 screen flash mismatch: %d %d %d %d\n",
                fr, fg, fb, fa);
        return 1;
    }

    printf("ANIM CONTRACT PASSED\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc >= 2) return runAnimContract(argv[1]);

    const char *base = "/tmp/fh_parity_test/";
    const char *batDir = "/tmp/fh_parity_test/battle/";
    mkdir("/tmp/fh_parity_test", 0755);
    mkdir(batDir, 0755);

    /* Synthetic battle/animations.txt in PR #8 export_animations.py format:
     * anim 7 has SE on cue 1 + screen flash (scope=2, no SE "-") on cue 2. */
    {
        FILE *f = fopen("/tmp/fh_parity_test/battle/animations.txt", "w");
        assert(f != NULL);
        fprintf(f, "# A <id> <frames> <cueCount>\n");
        fprintf(f, "# C <frame> <seName|-> <volume> <pitch> <pan> <flashScope> <r> <g> <b> <a> <duration>\n");
        fprintf(f, "A\t7\t6\t2\n");
        fprintf(f, "C\t1\tSlash1\t85\t100\t0\t0\t255\t255\t255\t255\t0\n");
        fprintf(f, "C\t2\t-\t90\t100\t0\t2\t255\t40\t40\t180\t10\n");
        fclose(f);
    }

    GameState gs;
    runtimeInit(&gs);
    runtimePartyAdd(&gs, 1);
    ActorState *a1 = actorGet(&gs, 1);
    assert(a1 != NULL);
    a1->equipsSet = true;
    a1->equips[0] = 12; /* weapon 12 */
    a1->equips[3] = 25; /* body armor 25 */
    a1->learned[42 >> 3] |= (uint8_t)(1u << (42 & 7)); /* skill 42 */

    /* Direct battle helper checks */
    assert(battleActorHasSkill(&gs, 1, 42));
    assert(!battleActorHasSkill(&gs, 1, 43));
    assert(battleActorHasWeapon(&gs, 1, 12));
    assert(!battleActorHasWeapon(&gs, 1, 99));
    assert(battleActorHasArmor(&gs, 1, 25));
    assert(!battleActorHasArmor(&gs, 1, 26));

    assert(eventsLoadAnimations(base));

    /* Build an autorun event exercising all batch-1 opcodes & branches. */
    const CmdSpec cmds[] = {
        /* Actor Has Skill 42 -> switch 1 ON */
        { 111, 0, "[4,1,3,42]" },
        { 121, 1, "[1,1,0]" },
        { 412, 0, "[]" },
        /* Actor Has Weapon 12 -> switch 2 ON */
        { 111, 0, "[4,1,4,12]" },
        { 121, 1, "[2,2,0]" },
        { 412, 0, "[]" },
        /* Actor Has Armor 25 -> switch 3 ON */
        { 111, 0, "[4,1,5,25]" },
        { 121, 1, "[3,3,0]" },
        { 412, 0, "[]" },
        /* Negative check: Actor Has Weapon 99 -> switch 4 stays OFF */
        { 111, 0, "[4,1,4,99]" },
        { 121, 1, "[4,4,0]" },
        { 412, 0, "[]" },
        /* Transparency ON (211: 0), Menu Disabled (135: 0), BattleBack (283) */
        { 211, 0, "[0]" },
        { 135, 0, "[0]" },
        { 283, 0, "[\"DungeonBack1\",\"DungeonBack2\"]" },
        /* Start timer 10s (124), check timer >= 5s (111 sub 3) -> switch 5 ON */
        { 124, 0, "[0,10]" },
        { 111, 0, "[3,5,0]" },
        { 121, 1, "[5,5,0]" },
        { 412, 0, "[]" },
        /* Flash (224) + Shake (225) + Show Animation 7 (212, no wait) */
        { 225, 0, "[4,5,10,false]" },
        { 212, 0, "[-1,7,false]" },
        /* Fadeout (221, waits 24 frames) then Erase Event (214) */
        { 221, 0, "[]" },
        { 214, 0, "[]" },
        { 0,   0, "[]" },
    };

    const char *evPath = "/tmp/fh_parity_test/events_compiled.bin";
    writeFhec(evPath, 1, cmds, (int)(sizeof(cmds) / sizeof(cmds[0])));

    eventsReset();
    assert(eventsLoadMap(evPath));

    /* Trigger autorun and run up to 221 (Fadeout wait). */
    eventsCheckAutorun(&gs);
    eventsUpdate(&gs);
    assert(runtimeGetSwitch(&gs, 1));
    assert(runtimeGetSwitch(&gs, 2));
    assert(runtimeGetSwitch(&gs, 3));
    assert(!runtimeGetSwitch(&gs, 4));
    assert(runtimeGetSwitch(&gs, 5));
    assert(eventsPlayerTransparent());
    assert(!eventsMenuEnabled());

    const char *b1 = NULL, *b2 = NULL;
    battleBackNames(&b1, &b2);
    assert(b1 && !strcmp(b1, "DungeonBack1"));
    assert(b2 && !strcmp(b2, "DungeonBack2"));

    int sec = 0;
    assert(eventsGetTimer(&sec) && sec == 10);

    int fr = 0, fg = 0, fb = 0, fa = 0;
    assert(eventsGetFlash(&fr, &fg, &fb, &fa));
    assert(fr == 255 && fg == 40 && fb == 40 && fa > 0);
    assert(eventsGetShakeX() != 0);

    /* Advance 30 frames: fadeout reaches 255, shake ends, flash fades out. */
    for (int i = 0; i < 30; i++) eventsUpdate(&gs);
    assert(eventsGetFadeAlpha() == 255);
    assert(eventsGetShakeX() == 0);
    assert(!eventsGetFlash(&fr, &fg, &fb, &fa));

    eventsReset();
    assert(!eventsPlayerTransparent());
    assert(eventsMenuEnabled());
    assert(eventsGetFadeAlpha() == 0);
    assert(!eventsGetTimer(&sec));

    printf("PARITY TEST PASSED\n");
    return 0;
}
