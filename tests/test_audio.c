// Host tests for MV audio command state: play, fade, save/replay, ME pause.
// Names are invented. No game audio is loaded.
#include "audio.h"
#include "events.h"
#include "runtime.h"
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

int main(void) {
    int fail = 0;
    mkdir("/tmp/fh_audio", 0777);
    audioInit("/tmp/fh_audio/");

    AudioSpec bgm = { "testdungeon", 80, 100, 0 };
    AudioSpec bgs = { "testwind", 60, 100, -20 };
    AudioSpec me = { "testfanfare", 90, 100, 0 };
    AudioSpec se = { "testclick", 90, 100, 0 };

    audioPlayBgm(&bgm);
    if (strcmp(audioCurrentBgm()->name, "testdungeon") || audioCurrentBgm()->volume != 80) {
        printf("play bgm failed\n"); fail = 1;
    }
    audioPlayBgs(&bgs);
    if (strcmp(audioCurrentBgs()->name, "testwind")) { printf("play bgs failed\n"); fail = 1; }

    audioSaveBgm();
    AudioSpec other = { "testbattle", 90, 110, 0 };
    audioPlayBgm(&other);
    if (strcmp(audioCurrentBgm()->name, "testbattle")) { printf("switch bgm failed\n"); fail = 1; }
    audioReplayBgm();
    if (strcmp(audioCurrentBgm()->name, "testdungeon")) { printf("replay bgm failed\n"); fail = 1; }

    audioPlayMe(&me);
    if (!audioBgmPausedByMe()) { printf("ME did not pause BGM\n"); fail = 1; }
    audioUpdate();   // host backend finishes ME and resumes BGM
    if (audioMePlaying() || audioBgmPausedByMe()) { printf("ME did not resume BGM\n"); fail = 1; }
    if (strcmp(audioCurrentBgm()->name, "testdungeon")) { printf("BGM lost after ME\n"); fail = 1; }

    audioPlaySe(&se);
    if (audioLastSeCount() < 1) { printf("SE not counted\n"); fail = 1; }
    audioStopSe();

    audioFadeBgm(1);
    if (audioBgmFadeFrames() != 60) { printf("fade frames %d\n", audioBgmFadeFrames()); fail = 1; }
    for (int i = 0; i < 60; i++) audioUpdate();
    if (audioCurrentBgm()->name[0] && audioBgmFadeFrames() != 0) {
        // after fade the voice is stopped; name may remain in the spec copy
    }
    if (audioBgmFadeFrames() != 0) { printf("fade did not finish\n"); fail = 1; }

    // Missing files and missing ndsp must stay silent, never crash.
    audioPlayBgm(&bgm);
    audioUpdate();

    // Event commands 241-251 through the interpreter.
    const char *path = "/tmp/fh_audio_events.bin";
    FILE *f = fopen(path, "wb");
    fwrite("FHEC", 1, 4, f);
    wr16(f, 1); wr16(f, 1); wr32(f, 1);
    wr16(f, 1); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    const char *cond = "{\"trigger\":3}";
    wr16(f, 0); wr16(f, 10); wr32(f, (uint32_t)strlen(cond));
    fwrite(cond, 1, strlen(cond), f);
    writeCmd(f, 241, "[{\"name\":\"testhall\",\"volume\":70,\"pitch\":100,\"pan\":0}]");
    writeCmd(f, 245, "[{\"name\":\"testrain\",\"volume\":50,\"pitch\":100,\"pan\":10}]");
    writeCmd(f, 250, "[{\"name\":\"testhit\",\"volume\":90,\"pitch\":100,\"pan\":0}]");
    writeCmd(f, 243, "[]");
    writeCmd(f, 241, "[{\"name\":\"testboss\",\"volume\":90,\"pitch\":100,\"pan\":0}]");
    writeCmd(f, 244, "[]");
    writeCmd(f, 242, "[1]");
    writeCmd(f, 246, "[1]");
    writeCmd(f, 251, "[]");
    writeCmd(f, 0, "[]");
    fclose(f);

    static GameState st;
    runtimeInit(&st);
    eventsReset();
    eventsSetPassability(alwaysPass);
    eventsSetPlayer(1, 1, 0);
    audioInit("/tmp/fh_audio/");
    if (!eventsLoadMap(path)) { printf("map load failed\n"); return 1; }
    eventsCheckAutorun(&st);
    for (int i = 0; i < 40 && eventsBusy(); i++) eventsUpdate(&st);
    if (strcmp(audioSavedBgm()->name, "testhall")) {
        printf("event save bgm got '%s'\n", audioSavedBgm()->name); fail = 1;
    }
    if (strcmp(audioCurrentBgm()->name, "testhall")) {
        printf("event replay bgm got '%s'\n", audioCurrentBgm()->name); fail = 1;
    }
    if (audioLastSeCount() < 1) { printf("event SE failed\n"); fail = 1; }

    // Save v3 round-trip; v1/v2 files still load through saveSelfTest.
    mkdir("/tmp/fh_audio_save", 0777);
    runtimeInit(&st);
    runtimePartyAdd(&st, 1);
    audioPlayBgm(&bgm);
    audioPlayBgs(&bgs);
    audioSaveBgm();
    SaveMeta meta = { 3, 4, 5, 1, 90, 80, 0 };
    if (!saveWrite("/tmp/fh_audio_save/", 0, &st, &meta)) { printf("save write\n"); fail = 1; }
    audioStopAll();
    static GameState loaded;
    SaveMeta got;
    if (!saveRead("/tmp/fh_audio_save/", 0, &loaded, &got)) { printf("save read\n"); fail = 1; }
    if (strcmp(audioCurrentBgm()->name, "testdungeon")) {
        printf("save bgm '%s'\n", audioCurrentBgm()->name); fail = 1;
    }
    if (strcmp(audioCurrentBgs()->name, "testwind")) {
        printf("save bgs '%s'\n", audioCurrentBgs()->name); fail = 1;
    }
    if (!saveSelfTest("/tmp/fh_audio_save")) { printf("save self-test\n"); fail = 1; }

    // Version 2 files have no audio tail; they must still load.
    {
        FILE *sf = fopen("/tmp/fh_audio_save/saves/slot0.sav", "r+b");
        if (sf) {
            uint16_t v2 = 2;
            fseek(sf, 4, SEEK_SET);
            fwrite(&v2, 2, 1, sf);
            fclose(sf);
            audioStopAll();
            if (!saveRead("/tmp/fh_audio_save/", 0, &loaded, &got)) {
                printf("v2 save failed to load\n"); fail = 1;
            }
        }
    }

    int pass = 0, total = 0;
    if (!eventsRunSelfTests(&pass, &total) || pass != total) {
        printf("event self-tests %d/%d\n", pass, total); fail = 1;
    }

    printf(fail ? "AUDIO TEST FAILED\n" : "AUDIO TEST PASSED\n");
    return fail;
}
