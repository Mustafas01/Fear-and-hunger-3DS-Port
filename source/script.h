#ifndef SCRIPT_H
#define SCRIPT_H

#include <stdbool.h>
#include <stdint.h>
#include "runtime.h"

// RPG Maker MV Script (355/655) and Plugin Command (356) support for the
// calls Fear & Hunger actually uses. Unknown / desktop-only commands are
// ignored so events keep running.

void scriptReset(void);

// Execute one Script line (or a 355 block already joined with '\n').
bool scriptExecute(GameState *s, const char *line);

// Execute a Plugin Command string. mapId/eventId identify the caller.
bool pluginExecute(GameState *s, const char *cmd, uint16_t mapId, uint16_t eventId);

bool scriptDashDisabled(void);
// Change Player Followers (216). Saved with the other script flags.
bool scriptFollowersVisible(void);
void scriptSetFollowersVisible(bool on);
bool scriptWordWrap(void);

// Lighting / visual plugin state (TerraxLighting + FilterController).
bool scriptLightingActive(void);
int  scriptPlayerLightRadius(void);
bool scriptLightSwitchOn(int id);          // Light on/off N; default off until turned on
bool scriptFlashlightOn(void);
int  scriptFlashlightRadius(void);
void scriptTickLights(void);               // radiusgrow interpolation
int  scriptFilterDarken(void);             // 0..255 extra overlay from filters

// Choice plugin commands (HIME): applied to the next Show Choices.
void scriptClearChoiceMods(void);
bool scriptChoiceDisabled(int index);
const char *scriptChoiceOverride(int index);   // NULL if unchanged

// Persist plugin/script runtime that is not already in GameState.
void scriptSaveWrite(void *fp);
bool scriptSaveRead(void *fp, uint16_t version);

#endif
