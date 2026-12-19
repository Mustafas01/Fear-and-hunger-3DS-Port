// Synthetic battle fixtures for head-destruction host tests.
// Names and ids are invented; nothing here comes from the game.
#include "head_fixtures.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

static void wr16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }
static void wr32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

static void writeFile(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fputs(text, f);
    fclose(f);
}

static void writeCmd(FILE *f, uint16_t code, const char *params) {
    wr16(f, code);
    wr16(f, 0);
    uint32_t n = (uint32_t)strlen(params);
    wr32(f, n);
    fwrite(params, 1, n, f);
}

void fhWriteHeadFixtures(const char *root) {
    char path[256];
    mkdir(root, 0777);
    snprintf(path, sizeof(path), "%s/battle", root);
    mkdir(path, 0777);

    snprintf(path, sizeof(path), "%s/actors.txt", root);
    writeFile(path, "x\nTestHero\n");
    snprintf(path, sizeof(path), "%s/party.txt", root);
    writeFile(path, "1\n");
    snprintf(path, sizeof(path), "%s/items.txt", root);
    writeFile(path, "x\n");
    snprintf(path, sizeof(path), "%s/weapons.txt", root);
    writeFile(path, "x\n");
    snprintf(path, sizeof(path), "%s/armors.txt", root);
    writeFile(path, "x\n");

    snprintf(path, sizeof(path), "%s/battle/enemies.txt", root);
    writeFile(path,
              "1\t80\t0\t4\t4\t1\t1\t3\t3\t0\t0\ttesttorso\t-\t-\tTestTorso\n"
              "2\t20\t0\t4\t4\t1\t1\t3\t3\t0\t0\ttesthead\t-\t-\tTestHead\n");
    snprintf(path, sizeof(path), "%s/battle/troops.txt", root);
    writeFile(path,
              "1\t1:0:0:0;2:40:0:0\t-\tDummyCollapse\n"
              "2\t1:0:0:0;2:40:0:0\t-\tDummyCollapse2\n"
              "5\t1:0:0:0;2:40:0:0\t-\tDummyAnnounce\n");
    snprintf(path, sizeof(path), "%s/battle/states.txt", root);
    writeFile(path,
              "1\t4\t0\t0\t0\t0\t0\t0\t100\t0\t\t\tKnockout\n"
              "2\t0\t0\t0\t0\t0\t0\t0\t50\t0\t\t\tDeathResist\n");
    snprintf(path, sizeof(path), "%s/battle/state_traits.txt", root);
    writeFile(path, "2\t1\n");

    snprintf(path, sizeof(path), "%s/battle/troop_events.bin", root);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fwrite("FHEC", 1, 4, f);
    wr16(f, 1);
    wr16(f, 0);
    wr32(f, 3);

    const char *headDown = "{\"enemyValid\":true,\"enemyIndex\":1,\"enemyHp\":0,\"span\":0}";

    wr16(f, 1); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    wr16(f, 0); wr16(f, 4); wr32(f, (uint32_t)strlen(headDown));
    fwrite(headDown, 1, strlen(headDown), f);
    writeCmd(f, 333, "[0,1,2]");
    writeCmd(f, 331, "[-1,1,0,99999,true]");
    writeCmd(f, 0, "[]");
    writeCmd(f, 0, "[]");

    wr16(f, 2); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    wr16(f, 0); wr16(f, 4); wr32(f, (uint32_t)strlen(headDown));
    fwrite(headDown, 1, strlen(headDown), f);
    writeCmd(f, 333, "[0,1,2]");
    writeCmd(f, 331, "[-1,1,0,99999,true]");
    writeCmd(f, 0, "[]");
    writeCmd(f, 0, "[]");

    wr16(f, 5); wr16(f, 0); wr16(f, 0); wr16(f, 1);
    wr16(f, 0); wr16(f, 2); wr32(f, (uint32_t)strlen(headDown));
    fwrite(headDown, 1, strlen(headDown), f);
    writeCmd(f, 121, "[8,8,0]");
    writeCmd(f, 0, "[]");
    fclose(f);
}
