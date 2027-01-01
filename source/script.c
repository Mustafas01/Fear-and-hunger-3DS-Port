// Script (355/655) and Plugin Command (356) interpreter.
// Patterns below are the engine-side equivalents of the MV calls the game
// uses; no game text is stored here.
#include "script.h"
#include "actors.h"
#include "lights.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool s_dashDisabled;
static bool s_followersHidden;
static bool s_wordWrap = true;
static bool s_lighting = true;
static int s_playerRadius = 300;
static int s_radiusTarget = 300;
static int s_radiusGrow;           // remaining frames of interpolation, 0 = idle
static bool s_lightOn[256];
static bool s_flashlight;
static int s_flashRadius = 200;
static int s_filterDark;
static bool s_choiceOff[8];
static char s_choiceText[8][48];

static const char *skipWs(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static bool startsWith(const char *s, const char *pre) {
    return strncmp(s, pre, strlen(pre)) == 0;
}

static int parseIntAt(const char *p, const char **end) {
    int v = 0, any = 0;
    p = skipWs(p);
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; any = 1; }
    if (end) *end = p;
    return any ? v : -1;
}

static bool parseQuoted(const char *p, char *out, size_t n, const char **end) {
    p = skipWs(p);
    if (*p != '\'' && *p != '"') return false;
    char q = *p++;
    size_t i = 0;
    while (*p && *p != q) {
        if (i + 1 < n) out[i++] = *p;
        p++;
    }
    if (*p != q) return false;
    out[i] = '\0';
    if (end) *end = p + 1;
    return true;
}

static void sanitizeSheet(char *s) {
    for (char *p = s; *p; p++) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) *p = '_';
    }
}

void scriptReset(void) {
    s_dashDisabled = false;
    s_followersHidden = false;
    s_wordWrap = true;
    s_lighting = true;
    s_playerRadius = 300;
    s_radiusTarget = 300;
    s_radiusGrow = 0;
    memset(s_lightOn, 0, sizeof(s_lightOn));
    s_flashlight = false;
    s_flashRadius = 200;
    s_filterDark = 0;
    scriptClearChoiceMods();
}

void scriptClearChoiceMods(void) {
    memset(s_choiceOff, 0, sizeof(s_choiceOff));
    memset(s_choiceText, 0, sizeof(s_choiceText));
}

bool scriptDashDisabled(void) { return s_dashDisabled; }
bool scriptFollowersVisible(void) { return !s_followersHidden; }
void scriptSetFollowersVisible(bool on) { s_followersHidden = !on; }
bool scriptWordWrap(void) { return s_wordWrap; }
bool scriptLightingActive(void) { return s_lighting; }
int scriptPlayerLightRadius(void) { return s_playerRadius; }
bool scriptLightSwitchOn(int id) {
    if (id <= 0) return true;          // unswitched lights stay on
    if (id > 255) return false;
    return s_lightOn[id];
}
bool scriptFlashlightOn(void) { return s_flashlight; }
int scriptFlashlightRadius(void) { return s_flashRadius; }
int scriptFilterDarken(void) { return s_filterDark; }

void scriptTickLights(void) {
    if (s_playerRadius == s_radiusTarget) { s_radiusGrow = 0; return; }
    int step = s_radiusGrow > 0 ? s_radiusGrow : 4;
    if (s_playerRadius < s_radiusTarget) {
        s_playerRadius += step;
        if (s_playerRadius > s_radiusTarget) s_playerRadius = s_radiusTarget;
    } else {
        s_playerRadius -= step;
        if (s_playerRadius < s_radiusTarget) s_playerRadius = s_radiusTarget;
    }
}

bool scriptChoiceDisabled(int index) {
    return index >= 0 && index < 8 && s_choiceOff[index];
}
const char *scriptChoiceOverride(int index) {
    if (index < 0 || index >= 8 || !s_choiceText[index][0]) return NULL;
    return s_choiceText[index];
}

static bool execOneScript(GameState *s, const char *line) {
    const char *p = skipWs(line);
    if (!*p) return true;

    // Desktop leftover: TouchInput.update = function() {}
    if (startsWith(p, "TouchInput.")) return true;
    if (startsWith(p, "$gamePlayer.refresh")) return true;

    if (startsWith(p, "$gameActors.actor(")) {
        p += strlen("$gameActors.actor(");
        const char *end = NULL;
        int id = parseIntAt(p, &end);
        if (id < 1) return true;
        p = skipWs(end);
        if (*p == ')') p++;
        p = skipWs(p);
        if (*p == '.') p++;
        if (startsWith(p, "setCharacterImage")) {
            p = strchr(p, '(');
            if (!p) return true;
            char sheet[48];
            if (!parseQuoted(p + 1, sheet, sizeof(sheet), &end)) return true;
            sanitizeSheet(sheet);
            p = skipWs(end);
            int index = 0;
            if (*p == ',') index = parseIntAt(p + 1, NULL);
            actorSetSprite(s, id, sheet, index);
            return true;
        }
        if (startsWith(p, "setBattlerImage")) {
            p = strchr(p, '(');
            if (!p) return true;
            char name[48];
            if (!parseQuoted(p + 1, name, sizeof(name), NULL)) return true;
            sanitizeSheet(name);
            actorSetBattler(s, id, name);
            return true;
        }
        if (startsWith(p, "setFaceImage")) {
            p = strchr(p, '(');
            if (!p) return true;
            char name[48];
            if (!parseQuoted(p + 1, name, sizeof(name), &end)) return true;
            sanitizeSheet(name);
            p = skipWs(end);
            int index = 0;
            if (*p == ',') index = parseIntAt(p + 1, NULL);
            actorSetFace(s, id, name, index);
            return true;
        }
        if (startsWith(p, "setMaxHp")) {
            p = strchr(p, '(');
            if (!p) return true;
            int value = parseIntAt(p + 1, NULL);
            if (value >= 0) actorSetMaxHp(s, id, value);
            return true;
        }
        return true;   // other actor scripts: ignore, do not crash
    }
    return true;
}

bool scriptExecute(GameState *s, const char *line) {
    if (!s || !line) return true;
    char buf[512];
    const char *p = line;
    while (*p) {
        size_t n = 0;
        while (*p && *p != '\n' && n + 1 < sizeof(buf)) buf[n++] = *p++;
        buf[n] = '\0';
        if (*p == '\n') p++;
        execOneScript(s, buf);
    }
    return true;
}

static void firstToken(const char *cmd, char *tok, size_t n, const char **rest) {
    const char *p = skipWs(cmd);
    size_t i = 0;
    while (*p && *p != ' ' && i + 1 < n) tok[i++] = *p++;
    tok[i] = '\0';
    *rest = skipWs(p);
}

static int tokEq(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

bool pluginExecute(GameState *s, const char *cmd, uint16_t mapId, uint16_t eventId) {
    (void)s; (void)mapId; (void)eventId;
    if (!cmd) return true;
    char tok[32];
    const char *rest = "";
    firstToken(cmd, tok, sizeof(tok), &rest);

    if (tokEq(tok, "GabText") || tokEq(tok, "ShowGab") || tokEq(tok, "ClearGab"))
        return true;   // handled by the event interpreter (needs the gab hook)

    if (tokEq(tok, "Light") || tokEq(tok, "Fire")) {
        char arg0[24];
        const char *more = "";
        firstToken(rest, arg0, sizeof(arg0), &more);
        if (tokEq(arg0, "on")) {
            int id = parseIntAt(more, NULL);
            if (id >= 1 && id <= 255) s_lightOn[id] = true;
        } else if (tokEq(arg0, "off")) {
            int id = parseIntAt(more, NULL);
            if (id >= 1 && id <= 255) s_lightOn[id] = false;
        } else if (tokEq(arg0, "radius") || tokEq(arg0, "radiusgrow")) {
            int r = parseIntAt(more, NULL);
            if (r >= 0) {
                s_radiusTarget = r;
                if (tokEq(arg0, "radius")) s_playerRadius = r;
                else s_radiusGrow = 6;
            }
        } else if (tokEq(arg0, "deactivate")) {
            s_lighting = false;
        } else if (tokEq(arg0, "activate")) {
            s_lighting = true;
        }
        if (tokEq(tok, "Fire") && !arg0[0]) s_lighting = true;
        return true;
    }
    if (tokEq(tok, "Flashlight")) {
        char arg0[24];
        const char *more = "";
        firstToken(rest, arg0, sizeof(arg0), &more);
        if (tokEq(arg0, "off")) s_flashlight = false;
        else {
            s_flashlight = true;
            int r = parseIntAt(tokEq(arg0, "on") ? more : rest, NULL);
            if (r > 0) s_flashRadius = r;
        }
        return true;
    }
    if (tokEq(tok, "RegionReveal") || tokEq(tok, "RegionHide") || tokEq(tok, "RegionReset"))
        return true;   // fog overlay is decorative on this port

    if (tokEq(tok, "DisableDashing")) { s_dashDisabled = true; return true; }
    if (tokEq(tok, "EnableDashing")) { s_dashDisabled = false; return true; }
    if (tokEq(tok, "EnableWordWrap")) { s_wordWrap = true; return true; }
    if (tokEq(tok, "DisableWordWrap")) { s_wordWrap = false; return true; }

    if (tokEq(tok, "disable_choice")) {
        int n = parseIntAt(rest, NULL);
        if (n >= 1 && n <= 8) s_choiceOff[n - 1] = true;
        return true;
    }
    if (tokEq(tok, "choice_text")) {
        const char *end = NULL;
        int n = parseIntAt(rest, &end);
        if (n >= 1 && n <= 8) {
            snprintf(s_choiceText[n - 1], sizeof(s_choiceText[0]), "%s", skipWs(end));
        }
        return true;
    }

    if (tokEq(tok, "createFilter") || tokEq(tok, "setFilter")) {
        // Approximate FilterController with a light darken; never stall.
        if (strstr(cmd, "SATURATION") || strstr(cmd, "saturation")) s_filterDark = 40;
        else if (s_filterDark < 24) s_filterDark = 24;
        return true;
    }
    if (tokEq(tok, "eraseFilter")) { s_filterDark = 0; return true; }

    // steamworks achievements and other desktop-only plugins: ignore.
    return true;
}

void scriptSaveWrite(void *fp) {
    FILE *f = (FILE *)fp;
    uint8_t flags = (uint8_t)((s_dashDisabled ? 1 : 0) | (s_wordWrap ? 2 : 0) |
                              (s_lighting ? 4 : 0) | (s_flashlight ? 8 : 0) |
                              (s_followersHidden ? 16 : 0));
    int32_t radius = s_playerRadius, target = s_radiusTarget, flash = s_flashRadius;
    int32_t dark = s_filterDark;
    fwrite(&flags, 1, 1, f);
    fwrite(&radius, 4, 1, f);
    fwrite(&target, 4, 1, f);
    fwrite(&flash, 4, 1, f);
    fwrite(&dark, 4, 1, f);
    fwrite(s_lightOn, 1, sizeof(s_lightOn), f);
}

bool scriptSaveRead(void *fp, uint16_t version) {
    if (version < 2) return true;
    FILE *f = (FILE *)fp;
    uint8_t flags = 0;
    int32_t radius = 300, target = 300, flash = 200, dark = 0;
    if (fread(&flags, 1, 1, f) != 1) return false;
    if (fread(&radius, 4, 1, f) != 1) return false;
    if (fread(&target, 4, 1, f) != 1) return false;
    if (fread(&flash, 4, 1, f) != 1) return false;
    if (fread(&dark, 4, 1, f) != 1) return false;
    if (fread(s_lightOn, 1, sizeof(s_lightOn), f) != sizeof(s_lightOn)) return false;
    s_dashDisabled = flags & 1;
    s_wordWrap = flags & 2;
    s_lighting = flags & 4;
    s_flashlight = flags & 8;
    s_followersHidden = (flags & 16) != 0;
    s_playerRadius = radius;
    s_radiusTarget = target;
    s_flashRadius = flash;
    s_filterDark = dark;
    return true;
}
