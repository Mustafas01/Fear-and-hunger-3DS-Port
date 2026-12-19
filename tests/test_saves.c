// Host tests for SD save versions 1, 2 and 3. All state is invented.
#include "save.h"
#include "runtime.h"
#include "script.h"
#include "audio.h"
#include "actors.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

static int fail;

static void expect(int cond, const char *msg) {
    if (!cond) { printf("%s\n", msg); fail = 1; }
}

int main(void) {
    const char *root = "/tmp/fh_saves/";
    mkdir("/tmp/fh_saves", 0777);
    mkdir("/tmp/fh_saves/saves", 0777);

    static GameState a, b;
    runtimeInit(&a);
    runtimeSetSwitch(&a, 7, true);
    runtimeSetVariable(&a, 3, 42);
    runtimeSetSelfSwitch(&a, 2, 9, 1, true);
    runtimePartyAdd(&a, 1);
    runtimeAddOwned(&a, DB_ITEM, 4, 2);
    a.gold = 15;
    actorGet(&a, 1);
    a.actors[1].hp = 11;
    a.actors[1].equips[0] = 2;
    a.actors[1].equipsSet = true;
    actorSetBattler(&a, 1, "testbattler");
    pluginExecute(&a, "DisableDashing", 1, 1);
    audioInit("/tmp/fh_saves/");
    AudioSpec bgm = { "testdungeon", 80, 100, 0 };
    audioPlayBgm(&bgm);

    SaveMeta m = { 5, 8, 9, 2, 70, 40 };
    expect(saveWrite(root, 0, &a, &m), "v3 write failed");

    SaveMeta n;
    scriptReset();
    audioStopAll();
    expect(saveRead(root, 0, &b, &n), "v3 read failed");
    expect(n.mapId == 5 && n.x == 8 && n.y == 9 && n.dir == 2, "v3 meta");
    expect(runtimeGetSwitch(&b, 7) && runtimeGetVariable(&b, 3) == 42, "v3 switches");
    expect(b.gold == 15 && b.actors[1].hp == 11, "v3 actor/gold");
    expect(strcmp(actorBattler(&b, 1), "testbattler") == 0, "v3 battler");
    expect(scriptDashDisabled(), "v3 plugin state");
    expect(strcmp(audioCurrentBgm()->name, "testdungeon") == 0, "v3 bgm");

    // Version 2 files have no audio tail.
    {
        FILE *sf = fopen("/tmp/fh_saves/saves/slot0.sav", "r+b");
        expect(sf != NULL, "open v3 for v2 patch");
        if (sf) {
            uint16_t v2 = 2;
            fseek(sf, 4, SEEK_SET);
            fwrite(&v2, 2, 1, sf);
            fclose(sf);
        }
        scriptReset();
        audioStopAll();
        expect(saveRead(root, 0, &b, &n), "v2 read failed");
        expect(runtimeGetSwitch(&b, 7), "v2 switches");
        expect(scriptDashDisabled(), "v2 plugin state");
    }

    // Version 1 files have neither plugin nor audio tails.
    {
        FILE *sf = fopen("/tmp/fh_saves/saves/slot0.sav", "r+b");
        expect(sf != NULL, "open for v1 patch");
        if (sf) {
            uint16_t v1 = 1;
            fseek(sf, 4, SEEK_SET);
            fwrite(&v1, 2, 1, sf);
            fclose(sf);
        }
        scriptReset();
        expect(saveRead(root, 0, &b, &n), "v1 read failed");
        expect(n.hunger == 70 && n.mind == 40, "v1 hunger/mind");
        expect(b.partyCount == 1 && b.actors[1].equips[0] == 2, "v1 party/equip");
    }

    expect(saveSelfTest("/tmp/fh_saves"), "saveSelfTest failed");
    printf(fail ? "SAVE TEST FAILED\n" : "SAVE TEST PASSED\n");
    return fail;
}
