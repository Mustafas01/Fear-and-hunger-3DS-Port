#ifndef AUDIO_H
#define AUDIO_H

// RPG Maker MV audio: BGM / BGS / ME / SE. Playback streams from the SD
// card and degrades to silence if ndsp, dspfirm.cdc, or the files are
// missing. No game audio is stored in the engine.

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char name[64];
    int volume;     // 0..100
    int pitch;      // 50..150, 100 = normal
    int pan;        // -100..100
} AudioSpec;

enum {
    SE_CURSOR = 0, SE_OK, SE_CANCEL, SE_BUZZER, SE_EQUIP, SE_SAVE, SE_LOAD,
    SE_BATTLE_START, SE_ESCAPE, SE_ENEMY_ATTACK, SE_ENEMY_DAMAGE, SE_ENEMY_COLLAPSE,
    SE_BOSS1, SE_BOSS2, SE_ACTOR_DAMAGE, SE_ACTOR_COLLAPSE, SE_RECOVERY, SE_MISS,
    SE_EVASION, SE_MAGIC_EVASION, SE_MAGIC_REFLECT, SE_SHOP, SE_USE_ITEM, SE_USE_SKILL
};

// root is "sdmc:/3ds/fearmap/" on device, or a host folder in tests.
void audioInit(const char *root);
void audioExit(void);
void audioUpdate(void);                 // call once per frame
bool audioReady(void);                  // ndsp + files; false = silent mode

void audioPlayBgm(const AudioSpec *s);
void audioFadeBgm(int seconds);
void audioSaveBgm(void);
void audioReplayBgm(void);
void audioPlayBgs(const AudioSpec *s);
void audioFadeBgs(int seconds);
void audioPlayMe(const AudioSpec *s);
void audioPlaySe(const AudioSpec *s);
void audioStopSe(void);

void audioPlaySystemSe(int soundIndex);
void audioOnTitle(void);
void audioOnMap(const char *mapDir);    // reads mapDir/audio.txt
void audioOnBattleStart(void);
void audioOnVictory(void);
void audioOnDefeat(void);
void audioOnBattleEnd(int result);      // 0 win, 1 escape, 2 lose
void audioOnGameOver(void);
void audioStopAll(void);

// Event commands 132 / 133 / 139.
void audioSetBattleBgm(const AudioSpec *s);
void audioSetVictoryMe(const AudioSpec *s);
void audioSetDefeatMe(const AudioSpec *s);

// Host / save helpers. Empty name means nothing is playing.
const AudioSpec *audioCurrentBgm(void);
const AudioSpec *audioCurrentBgs(void);
const AudioSpec *audioSavedBgm(void);
bool audioMePlaying(void);
bool audioBgmPausedByMe(void);
int  audioBgmFadeFrames(void);
int  audioLastSeCount(void);            // SE plays since audioInit (tests)

void audioSaveWrite(void *fp);
bool audioSaveRead(void *fp, uint16_t version);

#endif
