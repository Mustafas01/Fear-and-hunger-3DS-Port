// Host tests for Script / Plugin Command patterns used by the game.
// All names and ids below are invented.
#include "events.h"
#include "runtime.h"
#include "actors.h"
#include "script.h"
#include "lights.h"
#include "battle.h"
#include "save.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>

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

static int runMap(const char *path, GameState *st) {
    eventsReset();
    eventsSetPassability(alwaysPass);
    eventsSetPlayer(1, 1, 0);
    if (!eventsLoadMap(path)) return 0;
    eventsCheckAutorun(st);
    for (int i = 0; i < 80 && eventsBusy(); i++) {
        if (eventsMessageOpen()) eventsMessageInput(false, false, true, false);
        eventsUpdate(st);
    }
    return 1;
}

int main(void) {
    int fail = 0;
    static GameState st;
    runtimeInit(&st);
    scriptReset();
    runtimePartyAdd(&st, 1);
    actorGet(&st, 1);

    // Direct script calls matching the audited MV patterns.
    scriptExecute(&st, "$gameActors.actor(0001).setCharacterImage('testhero_alt', 3);");
    int idx = -1;
    const char *sheet = actorSprite(&st, 1, &idx);
    if (!sheet || strcmp(sheet, "testhero_alt") || idx != 3) {
        printf("setCharacterImage failed (%s %d)\n", sheet ? sheet : "?", idx);
        fail = 1;
    }
    scriptExecute(&st, "$gameActors.actor(1).setBattlerImage('testbattler');");
    if (strcmp(actorBattler(&st, 1), "testbattler")) {
        printf("setBattlerImage failed\n");
        fail = 1;
    }
    scriptExecute(&st, "$gameActors.actor(1).setFaceImage('testface', 2);");
    scriptExecute(&st, "$gameActors.actor(1).setMaxHp(77);");
    if (actorParam(&st, 1, 0) != 77) {
        printf("setMaxHp got %d\n", actorParam(&st, 1, 0));
        fail = 1;
    }
    scriptExecute(&st, "$gamePlayer.refresh();");
    scriptExecute(&st, "TouchInput.update = function() {}");

    pluginExecute(&st, "DisableDashing", 1, 1);
    if (!scriptDashDisabled()) { printf("dash not disabled\n"); fail = 1; }
    pluginExecute(&st, "EnableDashing", 1, 1);
    if (scriptDashDisabled()) { printf("dash stayed disabled\n"); fail = 1; }
    pluginExecute(&st, "Light on 5", 1, 1);
    if (!scriptLightSwitchOn(5)) { printf("Light on 5 failed\n"); fail = 1; }
    pluginExecute(&st, "Light off 5", 1, 1);
    if (scriptLightSwitchOn(5)) { printf("Light off 5 failed\n"); fail = 1; }
    pluginExecute(&st, "Light radiusgrow 120 #FFFFFF", 1, 1);
    pluginExecute(&st, "Fire radius 180 #FFFFFF", 1, 1);
    if (scriptPlayerLightRadius() != 180) {
        printf("Fire radius got %d\n", scriptPlayerLightRadius());
        fail = 1;
    }
    pluginExecute(&st, "Flashlight on 8 12 #FFFFFF", 1, 1);
    if (!scriptFlashlightOn()) { printf("flashlight\n"); fail = 1; }
    pluginExecute(&st, "steamworks activateachievement TEST_ONLY", 1, 1);
    pluginExecute(&st, "createFilter ZOOM zoomblur 2 screen", 1, 1);
    pluginExecute(&st, "eraseFilter ZOOM", 1, 1);
    pluginExecute(&st, "RegionReveal [1]", 1, 1);
    pluginExecute(&st, "disable_choice 2", 1, 1);
    pluginExecute(&st, "choice_text 1 Maybe", 1, 1);
    if (!scriptChoiceDisabled(1) || !scriptChoiceOverride(0) ||
        strcmp(scriptChoiceOverride(0), "Maybe")) {
        printf("choice plugin mods failed\n");
        fail = 1;
    }

    // Event-driven Script + Plugin Command + 655 continuation.
    const char *path = "/tmp/fh_script_events.bin";
    FILE *f = fopen(path, "wb");
    fwrite("FHEC", 1, 4, f);
    wr16(f, 1); wr16(f, 1); wr32(f, 1);
    wr16(f, 1); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    const char *cond = "{\"trigger\":3}";
    wr16(f, 0); wr16(f, 7); wr32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    writeCmd(f, 355, "[\"$gameActors.actor(1).setCharacterImage('testhero_script', 1);\"]");
    writeCmd(f, 655, "[\"$gamePlayer.refresh();\"]");
    writeCmd(f, 356, "[\"DisableDashing\"]");
    writeCmd(f, 356, "[\"Light on 7\"]");
    writeCmd(f, 356, "[\"steamworks activateachievement TEST_ONLY\"]");
    writeCmd(f, 121, "[9,9,0]");
    writeCmd(f, 0, "[]");
    fclose(f);

    runtimeInit(&st);
    runtimePartyAdd(&st, 1);
    if (!runMap(path, &st)) { printf("event map load failed\n"); return 1; }
    idx = -1;
    sheet = actorSprite(&st, 1, &idx);
    if (!sheet || strcmp(sheet, "testhero_script") || idx != 1) {
        printf("event script sprite failed (%s %d)\n", sheet ? sheet : "?", idx);
        fail = 1;
    }
    if (!scriptDashDisabled()) { printf("event DisableDashing failed\n"); fail = 1; }
    if (!scriptLightSwitchOn(7)) { printf("event Light on 7 failed\n"); fail = 1; }
    if (!runtimeGetSwitch(&st, 9)) { printf("event did not continue after plugins\n"); fail = 1; }

    // Lighting sidecar: invented dark map, player light, switched lamp.
    mkdir("/tmp/fh_lights", 0777);
    FILE *lf = fopen("/tmp/fh_lights/lights.txt", "w");
    fprintf(lf, "dark 1\nplayer 96\nkill C\n");
    fprintf(lf, "4 6 6 96 255 255 255 0 3 0\n");
    fclose(lf);
    lightsLoad("/tmp/fh_lights/");
    if (!lightsMapDark()) { printf("map should be dark\n"); fail = 1; }
    int near = lightsDarknessAt(1.5f, 1.5f, &st, 1, 1.5f, 1.5f);
    int far = lightsDarknessAt(12.5f, 12.5f, &st, 1, 1.5f, 1.5f);
    if (near != 0) { printf("player tile darkness %d\n", near); fail = 1; }
    if (far < 100) { printf("far tile not dark (%d)\n", far); fail = 1; }
    pluginExecute(&st, "Light on 3", 1, 1);
    int lamp = lightsDarknessAt(6.5f, 6.5f, &st, 1, 1.5f, 1.5f);
    if (lamp != 0) { printf("lamp tile darkness %d\n", lamp); fail = 1; }

    // Save round-trip of script/plugin state and actor visuals.
    mkdir("/tmp/fh_save_m2", 0777);
    runtimeInit(&st);
    runtimePartyAdd(&st, 1);
    actorSetSprite(&st, 1, "testhero_save", 2);
    actorSetBattler(&st, 1, "testbattler");
    actorSetMaxHp(&st, 1, 55);
    pluginExecute(&st, "DisableDashing", 1, 1);
    pluginExecute(&st, "Light on 4", 1, 1);
    SaveMeta meta = { 2, 3, 4, 1, 80, 60, 0 };
    if (!saveWrite("/tmp/fh_save_m2/", 0, &st, &meta)) { printf("save write\n"); fail = 1; }
    static GameState loaded;
    SaveMeta got;
    scriptReset();
    if (!saveRead("/tmp/fh_save_m2/", 0, &loaded, &got)) { printf("save read\n"); fail = 1; }
    idx = -1;
    sheet = actorSprite(&loaded, 1, &idx);
    if (!sheet || strcmp(sheet, "testhero_save") || idx != 2) {
        printf("save sprite failed\n"); fail = 1;
    }
    if (strcmp(actorBattler(&loaded, 1), "testbattler")) { printf("save battler\n"); fail = 1; }
    if (actorParam(&loaded, 1, 0) != 55) { printf("save maxhp %d\n", actorParam(&loaded, 1, 0)); fail = 1; }
    if (!scriptDashDisabled() || !scriptLightSwitchOn(4)) { printf("save plugin state\n"); fail = 1; }

    int pass = 0, total = 0;
    if (!eventsRunSelfTests(&pass, &total) || pass != total) {
        printf("event self-tests %d/%d\n", pass, total);
        fail = 1;
    } else printf("event self-tests %d/%d\n", pass, total);
    if (!battleSelfTest()) { printf("battle self-test failed\n"); fail = 1; }
    if (!saveSelfTest("/tmp/fh_save_m2")) { printf("save self-test failed\n"); fail = 1; }

    printf(fail ? "SCRIPT/PLUGIN TEST FAILED\n" : "SCRIPT/PLUGIN TEST PASSED\n");
    return fail;
}
