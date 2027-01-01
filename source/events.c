// ---------------------------------------------------------------------------
// Fear & Hunger 3DS port - event system (events.c)
//
//   1. Data structures
//   2. Minimal JSON readers (params arrays, page conditions)
//   3. Loading compiled event files into memory
//   4. Page selection
//   5. Resumable interpreter
//   6. Triggers
//   7. Message window
//   8. Self-tests
//
// Everything game-specific comes from the compiled files on the SD card.
// ---------------------------------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "events.h"
#include "followers.h"
#include "msgtext.h"
#include "rng.h"
#include "actors.h"
#include "gamedata.h"
#include "battle.h"
#include "script.h"
#include "audio.h"

// ===========================================================================
// 1. Data structures
// ===========================================================================

#define FH_MAX_PARAMS 12
#define FH_MAX_INDENT 32
#define FH_MAX_FRAMES 16
#define FH_MAX_CHOICES 8
#define FH_MSG_LINES 16

typedef struct {
    uint16_t code;
    int16_t indent;
    uint8_t paramCount;
    int32_t params[FH_MAX_PARAMS];  // positional; strings/arrays occupy a 0 slot
    int16_t sub[4];                 // first nested numeric array (tint colours)
    char *str;                      // first string, or choices joined by '\n'
    char *str2;                     // second top-level string (e.g. Change Battle Back)
} EventCommand;

typedef struct {
    bool switch1Valid, switch2Valid, variableValid;
    bool selfSwitchValid, itemValid, actorValid;
    uint16_t switch1Id, switch2Id, variableId, itemId, actorId;
    int32_t variableValue;
    char selfSwitchCh;
    uint8_t trigger;     // map: 0 action 1 player touch 2 event touch 3 autorun 4 parallel
                         // common: 0 none 1 autorun 2 parallel
    uint8_t priority;    // 0 below, 1 same as characters, 2 above
    bool through;
    uint16_t switchId;   // common event trigger switch
    // graphic + autonomous movement (build_events.py)
    char imgName[48];
    uint8_t imgIndex, imgDir, imgPattern;
    uint16_t tileId;
    uint8_t moveType, moveSpeed, moveFreq;
    bool walkAnime, stepAnime, dirFix;
    char *route;         // "code:p0:p1;..." (custom move route), may be NULL
    bool routeRepeat, routeSkip;
    // troop battle event pages
    bool turnEnding, turnValid, enemyValid, switchValid;
    int16_t turnA, turnB, enemyIndex, enemyHp, actorHp;
    uint8_t span;
} PageConditions;

// Live state of a map event as a character on the map (Game_Event).
typedef struct {
    int page;                // page the character was set up for (-2 = none yet)
    float rx, ry;            // real position in tiles (interpolates to x, y)
    uint8_t dir;             // 2 down 4 left 6 right 8 up
    uint8_t pattern, origPattern;
    float anim;
    int stop;                // frames standing still
    char img[48];
    uint8_t imgIndex;
    uint16_t tileId;
    uint8_t speed, freq;
    bool walkAnime, stepAnime, dirFix, through, transparent;
    // custom route (page) and forced route (Set Move Route, 205)
    const char *route;
    bool routeRepeat, routeSkip;
    int routeIdx, routeWait;
    char *forced;
    bool forcedRepeat, forcedSkip, forcedWaitFor;
    int forcedIdx;
} CharState;

typedef struct {
    PageConditions cond;
    EventCommand *cmds;
    uint16_t count;
} EventPage;

typedef struct {
    uint16_t id, x, y, pageCount;
    EventPage *pages;
    bool erased;
    CharState ch;
} MapEvent;

typedef struct {
    uint16_t mapId;
    uint32_t count;
    MapEvent *events;
} EventFile;

static EventFile s_map, s_common, s_troopEv;
// After Transfer Player the running script still points into the previous
// map's commands, so that map is kept until the main interpreter finishes.
static EventFile s_oldMap;

// ===========================================================================
// 2. Minimal JSON readers
// ===========================================================================

static const char *skipWs(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static const char *skipBracketed(const char *p) {
    int depth = 1;
    p++;
    while (depth > 0 && *p) {
        if (*p == '"') {
            p++;
            while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; }
            if (*p != '"') return NULL;
            p++;
            continue;
        }
        if (*p == '[' || *p == '{') depth++;
        else if (*p == ']' || *p == '}') depth--;
        p++;
    }
    return depth == 0 ? p : NULL;
}

static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Reads a JSON string at p (opening quote). Unescapes into buf (may be
// NULL). Non-ASCII \uXXXX becomes '?'. Returns pointer past the quote.
static const char *readJsonString(const char *p, char *buf, size_t bufSize, size_t *outLen) {
    if (*p != '"') return NULL;
    p++;
    size_t n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            char e = *p++;
            switch (e) {
                case 'n': c = '\n'; break;
                case 't': c = ' '; break;
                case 'r': c = '\r'; break;
                case 'b': case 'f': c = ' '; break;
                case 'u': {
                    int v = 0;
                    for (int k = 0; k < 4; k++) {
                        int h = hexVal(*p);
                        if (h < 0) return NULL;
                        v = v * 16 + h;
                        p++;
                    }
                    c = (v >= 32 && v < 127) ? (char)v : (v == '\n' ? '\n' : '?');
                    break;
                }
                default: c = e; break;   // \" \\ \/
            }
        }
        if (buf && n + 1 < bufSize) buf[n] = c;
        n++;
    }
    if (*p != '"') return NULL;
    if (buf && bufSize) buf[n < bufSize ? n : bufSize - 1] = '\0';
    if (outLen) *outLen = n;
    return p + 1;
}

static const char *readJsonNumber(const char *p, int32_t *out) {
    int neg = 0;
    int64_t v = 0;
    bool any = false;
    if (*p == '-') { neg = 1; p++; }
    while (*p >= '0' && *p <= '9') { if (v < 0x7FFFFFFF) v = v * 10 + (*p - '0'); any = true; p++; }
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') p++; }
    if (*p == 'e' || *p == 'E') { p++; if (*p == '+' || *p == '-') p++; while (*p >= '0' && *p <= '9') p++; }
    if (!any) return NULL;
    if (v > 0x7FFFFFFF) v = 0x7FFFFFFF;
    if (out) *out = (int32_t)(neg ? -v : v);
    return p;
}

static char *dupString(const char *p, const char **end) {
    size_t len = 0;
    if (!readJsonString(p, NULL, 0, &len)) return NULL;
    char *s = malloc(len + 1);
    if (!s) return NULL;
    *end = readJsonString(p, s, len + 1, NULL);
    return s;
}

// Parses a nested array: strings are joined into cmd->str with '\n'
// (Show Choices), numbers fill cmd->sub (Tint Screen colour).
static const char *parseNested(const char *p, EventCommand *cmd, bool first) {
    const char *start = p;
    p++;
    char joined[1024];
    size_t jn = 0;
    int nums = 0;
    bool anyString = false;

    for (;;) {
        p = skipWs(p);
        while (*p == ',') p = skipWs(p + 1);
        if (!*p) return NULL;
        if (*p == ']') { p++; break; }
        if (*p == '"') {
            char tmp[256];
            p = readJsonString(p, tmp, sizeof(tmp), NULL);
            if (!p) return NULL;
            if (first) {
                if (anyString && jn + 1 < sizeof(joined)) joined[jn++] = '\n';
                for (char *t = tmp; *t && jn + 1 < sizeof(joined); t++) joined[jn++] = *t;
            }
            anyString = true;
        } else if (*p == '[' || *p == '{') {
            p = skipBracketed(p);
            if (!p) return NULL;
        } else if (*p == 't' || *p == 'f' || *p == 'n') {
            while (*p >= 'a' && *p <= 'z') p++;
        } else {
            int32_t v;
            p = readJsonNumber(p, &v);
            if (!p) return NULL;
            if (first && nums < 4) cmd->sub[nums] = (int16_t)v;
            nums++;
        }
    }
    if (first && anyString && !cmd->str) {
        joined[jn] = '\0';
        cmd->str = malloc(jn + 1);
        if (cmd->str) memcpy(cmd->str, joined, jn + 1);
    }
    (void)start;
    return p;
}

// Find "key" inside [begin, end). Returns pointer to the value, or NULL.
static const char *objectValue(const char *begin, const char *end, const char *key) {
    size_t klen = strlen(key);
    for (const char *p = begin; p + klen + 2 < end; p++) {
        if (*p != '"') continue;
        if (strncmp(p + 1, key, klen) == 0 && p[1 + klen] == '"') {
            const char *v = skipWs(p + 2 + klen);
            if (v < end && *v == ':') return skipWs(v + 1);
        }
    }
    return NULL;
}

// Play BGM/BGS/ME/SE store {"name","volume","pitch","pan"} as the first param.
static bool flattenAudio(const char *obj, const char *end, EventCommand *cmd) {
    const char *name = objectValue(obj, end, "name");
    if (!name || *name != '"') return false;
    const char *nameEnd = NULL;
    cmd->str = dupString(name, &nameEnd);
    if (!cmd->str) return false;
    int32_t vol = 90, pitch = 100, pan = 0;
    const char *v;
    if ((v = objectValue(obj, end, "volume"))) vol = atoi(v);
    if ((v = objectValue(obj, end, "pitch"))) pitch = atoi(v);
    if ((v = objectValue(obj, end, "pan"))) pan = atoi(v);
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = vol;
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = pitch;
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = pan;
    (void)nameEnd;
    return true;
}

// Raw MV move route {"list":[{"code":N,"parameters":[a,b]}],"repeat":..,"skippable":..,"wait":..}
// becomes the flattened params map events already use.
static bool flattenMoveRoute(const char *obj, const char *end, EventCommand *cmd) {
    char route[1024];
    size_t rn = 0;
    const char *list = objectValue(obj, end, "list");
    if (list && *list == '[') {
        const char *q = list + 1;
        while (q < end) {
            q = skipWs(q);
            if (*q == ']') break;
            if (*q == ',') { q++; continue; }
            if (*q != '{') return false;
            const char *itemEnd = skipBracketed(q);
            if (!itemEnd || itemEnd > end) return false;
            const char *codeAt = objectValue(q, itemEnd, "code");
            int code = codeAt ? atoi(codeAt) : 0;
            int p0 = 0, p1 = 0;
            const char *par = objectValue(q, itemEnd, "parameters");
            if (par && *par == '[') {
                p0 = atoi(par + 1);
                const char *comma = strchr(par, ',');
                if (comma && comma < itemEnd) p1 = atoi(comma + 1);
            }
            if (code != 0 && rn + 24 < sizeof(route))
                rn += (size_t)snprintf(route + rn, sizeof(route) - rn, "%s%d:%d:%d",
                                       rn ? ";" : "", code, p0, p1);
            q = itemEnd;
        }
    }
    route[rn] = '\0';
    cmd->str = malloc(rn + 1);
    if (!cmd->str) return false;
    memcpy(cmd->str, route, rn + 1);
    const char *rep = objectValue(obj, end, "repeat");
    const char *skp = objectValue(obj, end, "skippable");
    const char *wt = objectValue(obj, end, "wait");
    int repeat = rep && *rep == 't';
    int skip = skp && *skp == 't';
    int wait = wt && *wt == 't';
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = repeat;
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = skip;
    if (cmd->paramCount < FH_MAX_PARAMS) cmd->params[cmd->paramCount++] = wait;
    return true;
}

// Positional parse of a command's params array.
static bool parseParams(const char *json, EventCommand *cmd) {
    const char *p = skipWs(json);
    if (*p != '[') return false;
    p++;
    bool firstNested = true;

    for (;;) {
        p = skipWs(p);
        while (*p == ',') p = skipWs(p + 1);
        if (!*p) return false;
        if (*p == ']') return true;

        int32_t value = 0;
        if (*p == '"') {
            if (!cmd->str) {
                const char *end = NULL;
                cmd->str = dupString(p, &end);
                p = end;
            } else if (!cmd->str2) {
                const char *end = NULL;
                cmd->str2 = dupString(p, &end);
                p = end;
            } else {
                p = readJsonString(p, NULL, 0, NULL);
            }
            if (!p) return false;
        } else if (*p == '[') {
            p = parseNested(p, cmd, firstNested);
            firstNested = false;
            if (!p) return false;
        } else if (*p == '{') {
            const char *objEnd = skipBracketed(p);
            if (!objEnd) return false;
            if (!cmd->str) {
                const char *nm = objectValue(p, objEnd, "name");
                if (nm && *nm == '"') {
                    if (!flattenAudio(p, objEnd, cmd)) return false;
                } else if (!flattenMoveRoute(p, objEnd, cmd)) {
                    return false;
                }
            }
            p = objEnd;
            continue;
        } else if (*p == 't' || *p == 'f' || *p == 'n') {
            value = (*p == 't');
            while (*p >= 'a' && *p <= 'z') p++;
        } else {
            p = readJsonNumber(p, &value);
            if (!p) return false;
        }
        if (cmd->paramCount < FH_MAX_PARAMS)
            cmd->params[cmd->paramCount++] = value;
    }
}

static bool parsePageConditions(const char *json, PageConditions *out) {
    memset(out, 0, sizeof(*out));
    out->priority = 1;
    out->imgDir = 2; out->imgPattern = 1;
    out->moveSpeed = 3; out->moveFreq = 3;
    out->walkAnime = true;
    out->routeRepeat = true;
    const char *p = skipWs(json);
    if (*p != '{') return false;
    p++;
    for (;;) {
        p = skipWs(p);
        while (*p == ',') p = skipWs(p + 1);
        if (!*p) return false;
        if (*p == '}') return true;

        char key[32];
        p = readJsonString(p, key, sizeof(key), NULL);
        if (!p) return false;
        p = skipWs(p);
        if (*p != ':') return false;
        p = skipWs(p + 1);

        if (*p == '"') {
            if (!strcmp(key, "route")) {
                const char *end = NULL;
                char *r = dupString(p, &end);
                if (!r || !end) { free(r); return false; }
                if (r[0]) out->route = r; else free(r);
                p = end;
                continue;
            }
            char str[48];
            p = readJsonString(p, str, sizeof(str), NULL);
            if (!p) return false;
            if (!strcmp(key, "selfSwitchCh") && str[0] >= 'A' && str[0] <= 'D')
                out->selfSwitchCh = str[0];
            else if (!strcmp(key, "imgName"))
                snprintf(out->imgName, sizeof(out->imgName), "%s", str);
        } else if (*p == 't' || *p == 'f') {
            bool v = (*p == 't');
            while (*p >= 'a' && *p <= 'z') p++;
            if (!strcmp(key, "switch1Valid")) out->switch1Valid = v;
            else if (!strcmp(key, "switch2Valid")) out->switch2Valid = v;
            else if (!strcmp(key, "variableValid")) out->variableValid = v;
            else if (!strcmp(key, "selfSwitchValid")) out->selfSwitchValid = v;
            else if (!strcmp(key, "itemValid")) out->itemValid = v;
            else if (!strcmp(key, "actorValid")) out->actorValid = v;
            else if (!strcmp(key, "through")) out->through = v;
            else if (!strcmp(key, "walkAnime")) out->walkAnime = v;
            else if (!strcmp(key, "stepAnime")) out->stepAnime = v;
            else if (!strcmp(key, "dirFix")) out->dirFix = v;
            else if (!strcmp(key, "routeRepeat")) out->routeRepeat = v;
            else if (!strcmp(key, "routeSkip")) out->routeSkip = v;
            else if (!strcmp(key, "turnEnding")) out->turnEnding = v;
            else if (!strcmp(key, "turnValid")) out->turnValid = v;
            else if (!strcmp(key, "enemyValid")) out->enemyValid = v;
            else if (!strcmp(key, "switchValid")) out->switchValid = v;
        } else if (*p == 'n') {
            while (*p >= 'a' && *p <= 'z') p++;
        } else if (*p == '[' || *p == '{') {
            p = skipBracketed(p);
            if (!p) return false;
        } else {
            int32_t v = 0;
            p = readJsonNumber(p, &v);
            if (!p) return false;
            if (!strcmp(key, "switch1Id")) out->switch1Id = (uint16_t)v;
            else if (!strcmp(key, "switch2Id")) out->switch2Id = (uint16_t)v;
            else if (!strcmp(key, "variableId")) out->variableId = (uint16_t)v;
            else if (!strcmp(key, "variableValue")) out->variableValue = v;
            else if (!strcmp(key, "itemId")) out->itemId = (uint16_t)v;
            else if (!strcmp(key, "actorId")) out->actorId = (uint16_t)v;
            else if (!strcmp(key, "trigger")) out->trigger = (uint8_t)v;
            else if (!strcmp(key, "priority")) out->priority = (uint8_t)v;
            else if (!strcmp(key, "switchId")) out->switchId = (uint16_t)v;
            else if (!strcmp(key, "imgIndex")) out->imgIndex = (uint8_t)v;
            else if (!strcmp(key, "imgDir")) out->imgDir = (uint8_t)v;
            else if (!strcmp(key, "imgPattern")) out->imgPattern = (uint8_t)v;
            else if (!strcmp(key, "tileId")) out->tileId = (uint16_t)v;
            else if (!strcmp(key, "moveType")) out->moveType = (uint8_t)v;
            else if (!strcmp(key, "moveSpeed")) out->moveSpeed = (uint8_t)v;
            else if (!strcmp(key, "moveFreq")) out->moveFreq = (uint8_t)v;
            else if (!strcmp(key, "turnA")) out->turnA = (int16_t)v;
            else if (!strcmp(key, "turnB")) out->turnB = (int16_t)v;
            else if (!strcmp(key, "enemyIndex")) out->enemyIndex = (int16_t)v;
            else if (!strcmp(key, "enemyHp")) out->enemyHp = (int16_t)v;
            else if (!strcmp(key, "actorHp")) out->actorHp = (int16_t)v;
            else if (!strcmp(key, "span")) out->span = (uint8_t)v;
        }
    }
}

// ===========================================================================
// 3. Loading
// ===========================================================================

static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void freeEvent(MapEvent *ev) {
    if (!ev) return;
    for (uint16_t p = 0; p < ev->pageCount; p++) {
        EventPage *pg = &ev->pages[p];
        free(pg->cond.route);
        for (uint16_t c = 0; c < pg->count; c++) { free(pg->cmds[c].str); free(pg->cmds[c].str2); }
        free(pg->cmds);
    }
    free(ev->pages);
    free(ev->ch.forced);
    memset(ev, 0, sizeof(*ev));
}

static void freeFile(EventFile *f) {
    if (f->events) {
        for (uint32_t e = 0; e < f->count; e++) freeEvent(&f->events[e]);
        free(f->events);
    }
    memset(f, 0, sizeof(*f));
}

// Scratch buffer for NUL-terminating JSON blobs.
static char *s_scratch;
static size_t s_scratchSize;

static const char *terminated(const unsigned char *src, uint32_t len) {
    if (len + 1 > s_scratchSize) {
        size_t n = len + 1 < 4096 ? 4096 : len + 1;
        char *b = realloc(s_scratch, n);
        if (!b) return NULL;
        s_scratch = b;
        s_scratchSize = n;
    }
    memcpy(s_scratch, src, len);
    s_scratch[len] = '\0';
    return s_scratch;
}

static bool loadFile(const char *path, EventFile *f) {
    freeFile(f);
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size < 12) { fclose(fp); return false; }
    unsigned char *buf = malloc((size_t)size);
    if (!buf) { fclose(fp); return false; }
    bool ok = fread(buf, 1, (size_t)size, fp) == (size_t)size;
    fclose(fp);

    const unsigned char *p = buf, *end = buf + size;
    #define NEED(n) do { if (p + (n) > end) { ok = false; goto done; } } while (0)

    if (!ok || memcmp(p, "FHEC", 4) != 0) { ok = false; goto done; }
    f->mapId = rd16(p + 6);
    f->count = rd32(p + 8);
    p += 12;
    f->events = calloc(f->count ? f->count : 1, sizeof(MapEvent));
    if (!f->events) { ok = false; goto done; }

    for (uint32_t e = 0; e < f->count; e++) {
        NEED(8);
        MapEvent *ev = &f->events[e];
        ev->id = rd16(p); ev->x = rd16(p + 2); ev->y = rd16(p + 4);
        ev->pageCount = rd16(p + 6);
        ev->ch.page = -2;
        ev->ch.rx = ev->x; ev->ch.ry = ev->y;
        ev->ch.dir = 2;
        p += 8;
        ev->pages = calloc(ev->pageCount ? ev->pageCount : 1, sizeof(EventPage));
        if (!ev->pages) { ok = false; goto done; }

        for (uint16_t pi = 0; pi < ev->pageCount; pi++) {
            NEED(8);
            EventPage *pg = &ev->pages[pi];
            uint16_t count = rd16(p + 2);
            uint32_t condLen = rd32(p + 4);
            p += 8;
            NEED(condLen);
            const char *cj = terminated(p, condLen);
            if (!cj || !parsePageConditions(cj, &pg->cond)) {
                // Missing conditions = always-true page (old files).
                free(pg->cond.route);
                memset(&pg->cond, 0, sizeof(pg->cond));
                pg->cond.priority = 1;
                pg->cond.imgDir = 2; pg->cond.imgPattern = 1;
                pg->cond.moveSpeed = 3; pg->cond.moveFreq = 3;
            }
            p += condLen;

            pg->cmds = calloc(count ? count : 1, sizeof(EventCommand));
            if (!pg->cmds) { ok = false; goto done; }
            pg->count = count;

            for (uint16_t c = 0; c < count; c++) {
                NEED(8);
                EventCommand *cmd = &pg->cmds[c];
                cmd->code = rd16(p);
                cmd->indent = (int16_t)rd16(p + 2);
                uint32_t len = rd32(p + 4);
                p += 8;
                NEED(len);
                const char *js = terminated(p, len);
                if (len && js) parseParams(js, cmd);   // tolerate odd params
                p += len;
            }
        }
    }
done:
    #undef NEED
    free(buf);
    if (!ok) freeFile(f);
    return ok;
}

uint16_t eventsMapId(void) { return s_map.mapId; }
uint32_t eventsCount(void) { return s_map.count; }

// --- lazy common events ----------------------------------------------------
// Boot only reads trigger metadata (id, trigger, switch, offset, size).
// Command lists are parsed on demand into a small cache.

typedef struct {
    uint16_t id;
    uint8_t trigger;
    uint16_t switchId;
    uint32_t offset, size;
    bool erased;
} CommonMeta;

#define FH_CE_CACHE 12

static CommonMeta *s_ceMeta;
static uint32_t s_ceCount;
static char s_cePath[192];
static MapEvent s_ceCache[FH_CE_CACHE];
static int s_ceSlotMeta[FH_CE_CACHE];
static uint32_t s_ceAge[FH_CE_CACHE];
static uint32_t s_ceClock;
static MapEvent s_ceOver[8];
static int s_ceOverMeta[8];
static uint32_t s_ceCached;

static bool parseEventBlob(const unsigned char *buf, uint32_t size, MapEvent *ev) {
    const unsigned char *p = buf, *end = buf + size;
    #define NEED(n) do { if (p + (n) > end) return false; } while (0)
    NEED(8);
    memset(ev, 0, sizeof(*ev));
    ev->id = rd16(p); ev->x = rd16(p + 2); ev->y = rd16(p + 4);
    ev->pageCount = rd16(p + 6);
    ev->ch.page = -2;
    ev->ch.dir = 2;
    p += 8;
    ev->pages = calloc(ev->pageCount ? ev->pageCount : 1, sizeof(EventPage));
    if (!ev->pages) return false;
    for (uint16_t pi = 0; pi < ev->pageCount; pi++) {
        NEED(8);
        EventPage *pg = &ev->pages[pi];
        uint16_t count = rd16(p + 2);
        uint32_t condLen = rd32(p + 4);
        p += 8;
        NEED(condLen);
        const char *cj = terminated(p, condLen);
        if (!cj || !parsePageConditions(cj, &pg->cond)) {
            free(pg->cond.route);
            memset(&pg->cond, 0, sizeof(pg->cond));
            pg->cond.priority = 1;
        }
        p += condLen;
        pg->cmds = calloc(count ? count : 1, sizeof(EventCommand));
        if (!pg->cmds) return false;
        pg->count = count;
        for (uint16_t c = 0; c < count; c++) {
            NEED(8);
            EventCommand *cmd = &pg->cmds[c];
            cmd->code = rd16(p);
            cmd->indent = (int16_t)rd16(p + 2);
            uint32_t len = rd32(p + 4);
            p += 8;
            NEED(len);
            const char *js = terminated(p, len);
            if (len && js) parseParams(js, cmd);
            p += len;
        }
    }
    #undef NEED
    return true;
}

static bool cePinned(const MapEvent *ev);

static void freeCommonIndex(void) {
    for (int i = 0; i < FH_CE_CACHE; i++) {
        if (s_ceSlotMeta[i] >= 0) freeEvent(&s_ceCache[i]);
        s_ceSlotMeta[i] = -1;
    }
    for (int i = 0; i < 8; i++) {
        if (s_ceOverMeta[i] >= 0) freeEvent(&s_ceOver[i]);
        s_ceOverMeta[i] = -1;
    }
    free(s_ceMeta);
    s_ceMeta = NULL;
    s_ceCount = 0;
    s_ceCached = 0;
    s_cePath[0] = '\0';
    memset(&s_common, 0, sizeof(s_common));
}

static bool scanCommonFile(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    unsigned char hdr[12];
    if (fread(hdr, 1, 12, fp) != 12 || memcmp(hdr, "FHEC", 4) != 0) { fclose(fp); return false; }
    uint32_t count = rd32(hdr + 8);
    s_ceMeta = calloc(count ? count : 1, sizeof(CommonMeta));
    if (!s_ceMeta) { fclose(fp); return false; }
    s_ceCount = count;
    for (uint32_t e = 0; e < count; e++) {
        long start = ftell(fp);
        unsigned char eh[8];
        if (fread(eh, 1, 8, fp) != 8) { fclose(fp); return false; }
        uint16_t pages = rd16(eh + 6);
        s_ceMeta[e].id = rd16(eh);
        s_ceMeta[e].offset = (uint32_t)start;
        for (uint16_t pi = 0; pi < pages; pi++) {
            unsigned char ph[8];
            if (fread(ph, 1, 8, fp) != 8) { fclose(fp); return false; }
            uint16_t cmds = rd16(ph + 2);
            uint32_t condLen = rd32(ph + 4);
            char *cj = malloc(condLen + 1);
            if (!cj) { fclose(fp); return false; }
            if (condLen && fread(cj, 1, condLen, fp) != condLen) { free(cj); fclose(fp); return false; }
            cj[condLen] = '\0';
            if (pi == 0) {
                PageConditions cond;
                if (parsePageConditions(cj, &cond)) {
                    s_ceMeta[e].trigger = cond.trigger;
                    s_ceMeta[e].switchId = cond.switchId;
                    free(cond.route);
                }
            }
            free(cj);
            for (uint16_t c = 0; c < cmds; c++) {
                unsigned char ch[8];
                if (fread(ch, 1, 8, fp) != 8) { fclose(fp); return false; }
                uint32_t len = rd32(ch + 4);
                if (fseek(fp, (long)len, SEEK_CUR) != 0) { fclose(fp); return false; }
            }
        }
        s_ceMeta[e].size = (uint32_t)(ftell(fp) - start);
    }
    fclose(fp);
    return true;
}

static bool loadCommonIndexFile(const char *compiledPath) {
    char idx[192];
    snprintf(idx, sizeof(idx), "%s", compiledPath);
    char *slash = strrchr(idx, '/');
    char *base = slash ? slash + 1 : idx;
    snprintf(base, sizeof(idx) - (size_t)(base - idx), "common_index.bin");
    FILE *fp = fopen(idx, "rb");
    if (!fp) return false;
    unsigned char hdr[8];
    bool ok = fread(hdr, 1, 8, fp) == 8 && memcmp(hdr, "FHCI", 4) == 0;
    uint16_t count = ok ? rd16(hdr + 6) : 0;
    if (ok) {
        s_ceMeta = calloc(count ? count : 1, sizeof(CommonMeta));
        ok = s_ceMeta != NULL;
    }
    for (uint16_t i = 0; ok && i < count; i++) {
        unsigned char rec[14];
        ok = fread(rec, 1, 14, fp) == 14;
        if (!ok) break;
        s_ceMeta[i].id = rd16(rec);
        s_ceMeta[i].trigger = rec[2];
        s_ceMeta[i].switchId = rd16(rec + 4);
        s_ceMeta[i].offset = rd32(rec + 6);
        s_ceMeta[i].size = rd32(rec + 10);
    }
    fclose(fp);
    if (!ok) { free(s_ceMeta); s_ceMeta = NULL; return false; }
    s_ceCount = count;
    return true;
}

static MapEvent *cacheLookup(int meta) {
    for (int i = 0; i < FH_CE_CACHE; i++)
        if (s_ceSlotMeta[i] == meta) { s_ceAge[i] = ++s_ceClock; return &s_ceCache[i]; }
    for (int i = 0; i < 8; i++)
        if (s_ceOverMeta[i] == meta) return &s_ceOver[i];
    return NULL;
}

static MapEvent *cacheAlloc(int meta) {
    int slot = -1;
    for (int i = 0; i < FH_CE_CACHE; i++) if (s_ceSlotMeta[i] < 0) { slot = i; break; }
    if (slot < 0) {
        uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < FH_CE_CACHE; i++) {
            if (cePinned(&s_ceCache[i])) continue;
            if (s_ceAge[i] < oldest) { oldest = s_ceAge[i]; slot = i; }
        }
    }
    if (slot >= 0) {
        if (s_ceSlotMeta[slot] >= 0) { freeEvent(&s_ceCache[slot]); s_ceCached--; }
        s_ceSlotMeta[slot] = meta;
        s_ceAge[slot] = ++s_ceClock;
        s_ceCached++;
        return &s_ceCache[slot];
    }
    for (int i = 0; i < 8; i++) {
        if (s_ceOverMeta[i] < 0) {
            s_ceOverMeta[i] = meta;
            s_ceCached++;
            return &s_ceOver[i];
        }
    }
    return NULL;
}

static MapEvent *loadCommonMeta(int meta) {
    if (meta < 0 || (uint32_t)meta >= s_ceCount) return NULL;
    MapEvent *hit = cacheLookup(meta);
    if (hit) {
        hit->erased = s_ceMeta[meta].erased;
        return hit;
    }
    MapEvent *ev = cacheAlloc(meta);
    if (!ev) return NULL;
    FILE *fp = fopen(s_cePath, "rb");
    if (!fp) return NULL;
    uint32_t size = s_ceMeta[meta].size;
    unsigned char *buf = malloc(size ? size : 1);
    bool ok = buf && fseek(fp, (long)s_ceMeta[meta].offset, SEEK_SET) == 0 &&
              fread(buf, 1, size, fp) == size && parseEventBlob(buf, size, ev);
    free(buf);
    fclose(fp);
    if (!ok) { freeEvent(ev); return NULL; }
    ev->erased = s_ceMeta[meta].erased;
    return ev;
}

static int metaIndexById(int id) {
    for (uint32_t i = 0; i < s_ceCount; i++)
        if (s_ceMeta[i].id == (uint16_t)id) return (int)i;
    return -1;
}

uint32_t eventsCommonCount(void) { return s_ceCount; }
uint32_t eventsCommonCached(void) { return s_ceCached; }

// ===========================================================================
// 4. Page selection
// ===========================================================================

static bool pageOk(const PageConditions *c, GameState *s, uint16_t mapId, uint16_t eventId) {
    if (c->switch1Valid && !runtimeGetSwitch(s, c->switch1Id)) return false;
    if (c->switch2Valid && !runtimeGetSwitch(s, c->switch2Id)) return false;
    // MV page variable condition is "variable >= value".
    if (c->variableValid && runtimeGetVariable(s, c->variableId) < c->variableValue) return false;
    if (c->selfSwitchValid &&
        !runtimeGetSelfSwitch(s, mapId, eventId, c->selfSwitchCh - 'A')) return false;
    if (c->itemValid && runtimeGetOwned(s, DB_ITEM, c->itemId) <= 0) return false;
    if (c->actorValid && (c->actorId > FH_MAX_ACTORS || !s->inParty[c->actorId])) return false;
    return true;
}

// Highest-numbered page whose conditions pass, or -1 (event is absent).
static int activePage(const MapEvent *ev, GameState *s) {
    if (ev->erased) return -1;
    for (int p = ev->pageCount - 1; p >= 0; p--)
        if (pageOk(&ev->pages[p].cond, s, s_map.mapId, ev->id)) return p;
    return -1;
}

// ===========================================================================
// 5. Resumable interpreter
// ===========================================================================

typedef struct {
    const EventCommand *cmds;
    uint16_t count;
    uint32_t pc;
    uint16_t eventId;            // map event that owns this script (0 = none)
    uint16_t mapId;              // map the script started on (self switches)
    MapEvent *owner;             // event/common event that started it (root only)
    bool branch[FH_MAX_INDENT];  // last If result per indent
} Frame;

enum { W_NONE, W_FRAMES, W_MESSAGE, W_BATTLE, W_TRANSFER, W_ROUTE, W_NAME, W_SAVE, W_GATHER };

// One interpreter = one call stack + wait state. The main interpreter runs
// action/touch/autorun events (and freezes the player); every parallel map
// event and parallel common event gets its own, like RPG Maker MV.
typedef struct {
    Frame stack[FH_MAX_FRAMES];
    int depth;
    int wait, waitFrames;
    int32_t choicePc;    // 102 awaiting a result (-1 none)
    int32_t battlePc;    // 301 awaiting a result (-1 none)
    int page;            // parallel: page this interpreter was set up for
    MapEvent *routeEv;   // W_ROUTE: waiting for this event's forced route
    bool routePlayer;    // W_ROUTE: waiting for the player's forced route
} Interp;

static Interp s_main = { .choicePc = -1, .battlePc = -1, .page = -1 };
static Interp s_battleInterp = { .choicePc = -1, .battlePc = -1, .page = -1 };
static Interp *I = &s_main;          // interpreter currently executing
static Interp *s_mapPar;             // one per map event (parallel)
static Interp *s_commonPar;          // one per common event (parallel)
static Interp *s_msgOwner, *s_battleOwner, *s_xferOwner, *s_saveOwner;

static bool cePinned(const MapEvent *ev) {
    if (!ev || !ev->pages) return false;
    const EventCommand *cmds = ev->pageCount ? ev->pages[0].cmds : NULL;
    Interp *list[2] = { &s_main, &s_battleInterp };
    for (int n = 0; n < 2; n++) {
        Interp *in = list[n];
        for (int d = 0; d < in->depth; d++) {
            if (in->stack[d].owner == ev) return true;
            if (cmds && in->stack[d].cmds == cmds) return true;
        }
    }
    for (uint32_t i = 0; s_commonPar && i < s_ceCount; i++) {
        Interp *in = &s_commonPar[i];
        for (int d = 0; d < in->depth; d++) {
            if (in->stack[d].owner == ev) return true;
            if (cmds && in->stack[d].cmds == cmds) return true;
        }
    }
    return false;
}

// Player info fed by main.c, for conditions and character data.
static int s_playerX, s_playerY, s_playerDir;   // dir: 2/4/6/8 like MV
static uint32_t s_buttons;

// Player as a character, used by Set Move Route targeting the player (-1).
static CharState s_playerCh;
static char *s_playerForced;
static bool s_playerForcedRepeat, s_playerForcedSkip;
static int s_playerForcedIdx;
static bool s_playerPulled;   // route changed tile position this frame

// Pictures (Show/Move/Tint/Erase Picture). Coordinates in MV screen pixels.
static EventPicture s_pics[FH_MAX_PICTURES + 1];
static bool s_gameOver;
static bool s_toTitle;           // 354 Return to Title (no Game Over screen)
static char s_gameOverWho[48];   // which event called it, for diagnostics
static int s_tint[4];
static bool s_playerTransparent;
static bool s_menuEnabled = true;
static int s_fadeAlpha;
static int s_fadeTarget;
static int s_fadeFrames;
static int s_flashR, s_flashG, s_flashB, s_flashA;
static int s_flashDur, s_flashLeft;
static int s_shakePower, s_shakeSpeed, s_shakeLeft;
static float s_shakePhase;
static int s_shakeX;
static bool s_timerActive;
static int s_timerFrames;
static bool s_saveEnabled = true;
static bool s_gatherRequest;
static int s_tilesetRequest;
static char s_actorNick[FH_MAX_ACTORS + 1][32];
static int  s_weatherType, s_weatherTargetType;
static float s_weatherPower, s_weatherTargetPower;
static int  s_weatherDur;
static float s_scrollX, s_scrollY;
static int  s_scrollDir, s_scrollLeft;
static float s_scrollSpeed;

#define FH_MAX_ANIMS 512
typedef struct {
    bool valid;
    char seName[48];
    int seVol, sePitch, sePan;
    int flashScope, flashR, flashG, flashB, flashA, flashDur;
    int waitFrames;
} AnimDef;
static AnimDef s_anims[FH_MAX_ANIMS];
static void (*s_gab)(const char *) = NULL;
static char s_gabText[256];

// Message window state
static bool s_msgOpen;
static char s_msgLines[FH_MSG_LINES][MSG_COLS + 1];
static int s_msgLineCount;
static char s_speaker[64];
static char s_choices[FH_MAX_CHOICES][MSG_COLS + 1];
static int s_choiceCount, s_choiceCursor, s_choiceCancel;
static int s_choiceResult;         // index, or FH_MAX_CHOICES for cancel branch

// Pending requests
static int s_battleTroop;
static bool s_battleEscape, s_battleLose;
static int s_xferMap, s_xferX, s_xferY, s_xferDir;
static Interp *s_nameOwner;
static int s_nameActor, s_nameMax;

static GameState *s_state;   // state used by message formatting

void eventsSetGabHandler(void (*fn)(const char *)) { s_gab = fn; }
// The player is frozen while the main interpreter runs or a message is up
// (MV: $gameMap.isEventRunning() || $gameMessage.isBusy()).
bool eventsBusy(void) { return s_main.depth > 0 || s_msgOpen; }
bool eventsGameOver(void) { return s_gameOver; }
bool eventsReturnToTitle(void) { return s_gameOver && s_toTitle; }
const char *eventsGameOverCause(void) { return s_gameOverWho; }
void eventsGetTint(int *r, int *g, int *b, int *gray) {
    *r = s_tint[0]; *g = s_tint[1]; *b = s_tint[2]; *gray = s_tint[3];
}
bool eventsPlayerTransparent(void) { return s_playerTransparent; }
bool eventsMenuEnabled(void) { return s_menuEnabled; }
int  eventsGetFadeAlpha(void) { return s_fadeAlpha; }
bool eventsGetFlash(int *r, int *g, int *b, int *alpha) {
    if (s_flashLeft <= 0 || s_flashDur <= 0) return false;
    *r = s_flashR; *g = s_flashG; *b = s_flashB;
    *alpha = (s_flashA * s_flashLeft) / s_flashDur;
    return *alpha > 0;
}
int  eventsGetShakeX(void) { return s_shakeX; }
bool eventsGetTimer(int *seconds) {
    if (!s_timerActive) return false;
    if (seconds) *seconds = s_timerFrames > 0 ? (s_timerFrames + 59) / 60 : 0;
    return true;
}
bool eventsSaveEnabled(void) { return s_saveEnabled; }
int eventsTakeTilesetRequest(void) {
    int r = s_tilesetRequest;
    s_tilesetRequest = 0;
    return r;
}
bool eventsTakeGatherRequest(void) {
    bool r = s_gatherRequest;
    s_gatherRequest = false;
    return r;
}
const char *eventsActorNickname(int actorId) {
    if (actorId < 1 || actorId > FH_MAX_ACTORS) return "";
    return s_actorNick[actorId];
}
void eventsGetWeather(int *type, int *power) {
    if (type) *type = s_weatherType;
    if (power) *power = (int)(s_weatherPower + 0.5f);
}
void eventsGetScrollOffset(int *ox, int *oy) {
    if (ox) *ox = (int)s_scrollX;
    if (oy) *oy = (int)s_scrollY;
}

static void triggerFlash(int r, int g, int b, int a, int dur) {
    if (dur <= 0 || a <= 0) return;
    s_flashR = r < 0 ? 0 : (r > 255 ? 255 : r);
    s_flashG = g < 0 ? 0 : (g > 255 ? 255 : g);
    s_flashB = b < 0 ? 0 : (b > 255 ? 255 : b);
    s_flashA = a > 255 ? 255 : a;
    s_flashDur = dur;
    s_flashLeft = dur;
}

bool eventsLoadAnimations(const char *dir) {
    memset(s_anims, 0, sizeof(s_anims));
    if (!dir || !dir[0]) return false;
    char path[256];
    snprintf(path, sizeof(path), "%sbattle/animations.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(path, sizeof(path), "%sanimations.txt", dir);
        f = fopen(path, "r");
    }
    if (!f) return false;
    char line[256];
    int loaded = 0;
    int curId = 0;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        // PR #8 export_animations.py format:
        //   A<TAB>id<TAB>frames<TAB>cueCount
        //   C<TAB>frame<TAB>seName|-<TAB>vol<TAB>pitch<TAB>pan<TAB>flashScope<TAB>r<TAB>g<TAB>b<TAB>a<TAB>flashDur
        char *cols[12];
        int nc = 0;
        char *p = line;
        while (nc < 12) {
            cols[nc++] = p;
            char *tab = strchr(p, '\t');
            if (!tab) break;
            *tab = '\0';
            p = tab + 1;
        }
        if (cols[0][0] == 'A' && cols[0][1] == '\0' && nc >= 3) {
            int id = atoi(cols[1]);
            int frames = atoi(cols[2]);
            if (id >= 1 && id < FH_MAX_ANIMS) {
                curId = id;
                AnimDef *ad = &s_anims[id];
                ad->valid = true;
                int wf = frames * 4;
                if (wf < 8) wf = 8;
                if (wf > 60) wf = 60;
                ad->waitFrames = wf;
                loaded++;
            } else {
                curId = 0;
            }
            continue;
        }
        if (cols[0][0] == 'C' && cols[0][1] == '\0' && curId >= 1 && curId < FH_MAX_ANIMS && nc >= 12) {
            AnimDef *ad = &s_anims[curId];
            if (!ad->seName[0] && cols[2][0] && !(cols[2][0] == '-' && (cols[2][1] == '\0' || cols[2][1] == '\r' || cols[2][1] == '\n'))) {
                size_t len = strcspn(cols[2], "\r\n");
                if (len >= sizeof(ad->seName)) len = sizeof(ad->seName) - 1;
                memcpy(ad->seName, cols[2], len);
                ad->seName[len] = '\0';
                ad->seVol = atoi(cols[3]);
                ad->sePitch = atoi(cols[4]);
                ad->sePan = atoi(cols[5]);
            }
            if (ad->flashScope == 0) {
                int scope = atoi(cols[6]);
                if (scope > 0) {
                    ad->flashScope = scope;
                    ad->flashR = atoi(cols[7]);
                    ad->flashG = atoi(cols[8]);
                    ad->flashB = atoi(cols[9]);
                    ad->flashA = atoi(cols[10]);
                    ad->flashDur = atoi(cols[11]);
                }
            }
        }
    }
    fclose(f);
    return loaded > 0;
}

static int playAnimation(int animId) {
    if (animId < 1 || animId >= FH_MAX_ANIMS || !s_anims[animId].valid) return 12;
    const AnimDef *ad = &s_anims[animId];
    if (ad->seName[0]) {
        AudioSpec spec;
        memset(&spec, 0, sizeof(spec));
        snprintf(spec.name, sizeof(spec.name), "%s", ad->seName);
        spec.volume = ad->seVol > 0 ? ad->seVol : 90;
        spec.pitch = ad->sePitch > 0 ? ad->sePitch : 100;
        spec.pan = ad->sePan;
        audioPlaySe(&spec);
    }
    if (ad->flashScope == 2 && ad->flashDur > 0) {
        triggerFlash(ad->flashR, ad->flashG, ad->flashB, ad->flashA, ad->flashDur);
    }
    return ad->waitFrames > 0 ? ad->waitFrames : 12;
}

static void updateScreenFx(void) {
    if (s_fadeFrames > 0) {
        s_fadeAlpha += (s_fadeTarget - s_fadeAlpha) / s_fadeFrames;
        s_fadeFrames--;
        if (s_fadeFrames == 0) s_fadeAlpha = s_fadeTarget;
    }
    if (s_flashLeft > 0) s_flashLeft--;
    if (s_shakeLeft > 0) {
        s_shakePhase += (float)s_shakeSpeed * 0.5f;
        int amp = s_shakePower * 2;
        int dir = (((int)s_shakePhase) & 1) ? 1 : -1;
        s_shakeX = dir * amp;
        s_shakeLeft--;
        if (s_shakeLeft == 0) s_shakeX = 0;
    } else {
        s_shakeX = 0;
    }
    if (s_timerActive && s_timerFrames > 0) s_timerFrames--;
    if (s_weatherDur > 0) {
        s_weatherPower += (s_weatherTargetPower - s_weatherPower) / (float)s_weatherDur;
        s_weatherDur--;
        if (s_weatherDur <= 0) {
            s_weatherPower = s_weatherTargetPower;
            s_weatherType = s_weatherTargetType;
        }
    }
    if (s_scrollLeft > 0) {
        float step = s_scrollSpeed;
        if (step > (float)s_scrollLeft) step = (float)s_scrollLeft;
        if (s_scrollDir == 2) s_scrollY += step;
        else if (s_scrollDir == 8) s_scrollY -= step;
        else if (s_scrollDir == 4) s_scrollX -= step;
        else if (s_scrollDir == 6) s_scrollX += step;
        s_scrollLeft -= (int)(step + 0.5f);
        if (s_scrollLeft < 0) s_scrollLeft = 0;
    }
}

static MapEvent *findMapEvent(uint16_t id);

static bool pushFrame(const EventCommand *cmds, uint16_t count, uint16_t eventId) {
    if (I->depth >= FH_MAX_FRAMES || !cmds) return false;
    Frame *f = &I->stack[I->depth++];
    memset(f, 0, sizeof(*f));
    f->cmds = cmds;
    f->count = count;
    f->eventId = eventId;
    f->mapId = s_map.mapId;
    return true;
}

static bool startOwned(MapEvent *owner, const EventPage *pg, uint16_t eventId) {
    if (!pushFrame(pg->cmds, pg->count, eventId)) return false;
    I->stack[I->depth - 1].owner = owner;
    return true;
}

static Interp *makeInterps(uint32_t n) {
    Interp *a = calloc(n ? n : 1, sizeof(Interp));
    for (uint32_t i = 0; a && i < n; i++) {
        a[i].choicePc = -1; a[i].battlePc = -1; a[i].page = -1;
    }
    return a;
}

static void releaseInterps(Interp **arr) {
    if (*arr) {
        if (s_msgOwner >= *arr && s_msgOwner < *arr + 1) s_msgOwner = NULL;
        free(*arr);
        *arr = NULL;
    }
    // Ownership pointers into the freed array are no longer valid.
    s_msgOwner = (s_msgOwner == &s_main) ? s_msgOwner : NULL;
    if (s_battleOwner != &s_main) s_battleOwner = NULL;
    if (s_xferOwner != &s_main) s_xferOwner = NULL;
}

bool eventsLoadMap(const char *path) {
    releaseInterps(&s_mapPar);
    if (s_main.wait == W_ROUTE) { s_main.wait = W_NONE; s_main.routeEv = NULL; }
    freeFile(&s_oldMap);
    if (s_main.depth > 0) {
        s_oldMap = s_map;
        memset(&s_map, 0, sizeof(s_map));
    }
    bool ok = loadFile(path, &s_map);
    s_mapPar = makeInterps(s_map.count);
    return ok;
}

bool eventsLoadCommon(const char *path) {
    releaseInterps(&s_commonPar);
    freeCommonIndex();
    for (int i = 0; i < FH_CE_CACHE; i++) s_ceSlotMeta[i] = -1;
    for (int i = 0; i < 8; i++) s_ceOverMeta[i] = -1;
    snprintf(s_cePath, sizeof(s_cePath), "%s", path ? path : "");
    bool ok = loadCommonIndexFile(path) || scanCommonFile(path);
    if (!ok) { freeCommonIndex(); return false; }
    s_common.count = s_ceCount;
    s_commonPar = makeInterps(s_ceCount);
    return true;
}

const EventPicture *eventsGetPicture(int id) {
    if (id < 1 || id > FH_MAX_PICTURES || !s_pics[id].used) return NULL;
    return &s_pics[id];
}

void eventsSetPlayer(int x, int y, int dir) {
    static const int toMv[4] = { 2, 4, 6, 8 };
    // A running player route owns the tile position until it finishes.
    if (!s_playerForced) {
        s_playerX = x; s_playerY = y;
        s_playerCh.rx = (float)x; s_playerCh.ry = (float)y;
    }
    s_playerDir = toMv[dir & 3];
    s_playerCh.dir = (uint8_t)s_playerDir;
}

bool eventsPlayerRouteActive(void) { return s_playerForced != NULL; }

static int playerDir03(int mv) {
    return mv == 4 ? 1 : mv == 6 ? 2 : mv == 8 ? 3 : 0;
}

bool eventsPullPlayer(int *x, int *y, int *dir) {
    if (x) *x = s_playerX;
    if (y) *y = s_playerY;
    if (dir) *dir = playerDir03(s_playerDir);
    bool moved = s_playerPulled || s_playerForced;
    s_playerPulled = false;
    return moved;
}

bool eventsPlayerPose(float *x, float *y, int *dir03, int *pattern) {
    if (!s_playerForced && s_playerCh.rx == (float)s_playerX && s_playerCh.ry == (float)s_playerY)
        return false;
    if (x) *x = s_playerCh.rx;
    if (y) *y = s_playerCh.ry;
    if (dir03) *dir03 = playerDir03(s_playerCh.dir);
    if (pattern) *pattern = s_playerCh.pattern < 3 ? s_playerCh.pattern : 1;
    return true;
}

void eventsSetButtons(uint32_t held) { s_buttons = held; }

// MV picture animation: each frame moves 1/d of the remaining distance.
static void updatePictures(void) {
    for (int i = 1; i <= FH_MAX_PICTURES; i++) {
        EventPicture *p = &s_pics[i];
        if (!p->used) continue;
        if (p->duration > 0) {
            float d = (float)p->duration;
            p->x = (p->x * (d - 1) + p->tx) / d;
            p->y = (p->y * (d - 1) + p->ty) / d;
            p->scaleX = (p->scaleX * (d - 1) + p->tsx) / d;
            p->scaleY = (p->scaleY * (d - 1) + p->tsy) / d;
            p->opacity = (p->opacity * (d - 1) + p->topacity) / d;
            p->duration--;
        }
        if (p->toneDuration > 0) {
            float d = (float)p->toneDuration;
            for (int k = 0; k < 4; k++)
                p->tone[k] = (p->tone[k] * (d - 1) + p->toneTarget[k]) / d;
            p->toneDuration--;
        }
    }
}
static void resetInterp(Interp *in) {
    if (s_msgOwner == in) { s_msgOpen = false; s_msgOwner = NULL; }
    if (s_battleOwner == in) s_battleOwner = NULL;
    if (s_xferOwner == in) s_xferOwner = NULL;
    if (s_nameOwner == in) s_nameOwner = NULL;
    in->depth = 0;
    in->wait = W_NONE;
    in->choicePc = -1;
    in->battlePc = -1;
    in->page = -1;
}

void eventsReset(void) {
    resetInterp(&s_main);
    for (uint32_t i = 0; s_mapPar && i < s_map.count; i++) resetInterp(&s_mapPar[i]);
    for (uint32_t i = 0; s_commonPar && i < s_ceCount; i++) resetInterp(&s_commonPar[i]);
    for (uint32_t i = 0; s_ceMeta && i < s_ceCount; i++) s_ceMeta[i].erased = false;
    for (int i = 0; i < FH_CE_CACHE; i++)
        if (s_ceSlotMeta[i] >= 0) s_ceCache[i].erased = false;
    memset(s_pics, 0, sizeof(s_pics));
    memset(s_tint, 0, sizeof(s_tint));
    s_playerTransparent = false;
    s_menuEnabled = true;
    s_fadeAlpha = s_fadeTarget = s_fadeFrames = 0;
    s_flashR = s_flashG = s_flashB = s_flashA = s_flashDur = s_flashLeft = 0;
    s_shakePower = s_shakeSpeed = s_shakeLeft = s_shakeX = 0;
    s_shakePhase = 0.0f;
    s_timerActive = false;
    s_timerFrames = 0;
    s_saveEnabled = true;
    memset(s_actorNick, 0, sizeof(s_actorNick));
    s_weatherType = s_weatherTargetType = 0;
    s_weatherPower = s_weatherTargetPower = 0.0f;
    s_weatherDur = 0;
    s_scrollX = s_scrollY = 0.0f;
    s_scrollDir = s_scrollLeft = 0;
    s_scrollSpeed = 0.0f;
    s_gatherRequest = false;
    s_tilesetRequest = 0;
    s_gameOver = s_toTitle = false;
    s_gameOverWho[0] = '\0';
    s_gabText[0] = '\0';
    scriptReset();
    scriptClearChoiceMods();
    s_msgOpen = false;
    free(s_playerForced);
    s_playerForced = NULL;
    s_playerForcedIdx = 0;
}

void eventsAbort(void) {
    resetInterp(&s_main);
}

// Stops one interpreter and disables the event that started it until the
// map reloads. Picks whoever is holding things up: a pending transfer,
// the open message, or else the main interpreter.
void eventsSuspendCurrent(void) {
    Interp *target = s_xferOwner ? s_xferOwner
                   : (s_msgOpen && s_msgOwner) ? s_msgOwner : &s_main;
    if (target->depth > 0 && target->stack[0].owner)
        target->stack[0].owner->erased = true;
    resetInterp(target);
}

static int countParallel(void) {
    int n = 0;
    for (uint32_t i = 0; s_mapPar && i < s_map.count; i++) n += s_mapPar[i].depth > 0;
    for (uint32_t i = 0; s_commonPar && i < s_ceCount; i++) n += s_commonPar[i].depth > 0;
    return n;
}

const char *eventsDebugStatus(void) {
    static char buf[64];
    Interp *in = s_main.depth ? &s_main : NULL;
    if (!in) {
        int n = countParallel();
        if (!n) return "";
        snprintf(buf, sizeof(buf), "parallel events running: %d", n);
        return buf;
    }
    const Frame *f = &in->stack[in->depth - 1];
    const Frame *root = &in->stack[0];
    bool common = root->owner && root->eventId == 0;
    static const char *waits[] = { "run", "wait", "msg", "battle", "xfer", "route", "name" };
    unsigned code = f->pc < f->count ? f->cmds[f->pc].code : 0;
    snprintf(buf, sizeof(buf), "%s %u pc %lu/%u cmd %u %s d%d +%dp",
        common ? "CE" : "EV",
        root->owner ? root->owner->id : 0,
        (unsigned long)f->pc, f->count, code, waits[in->wait], in->depth,
        countParallel());
    return buf;
}

static const MapEvent *findCommon(int id) {
    int meta = metaIndexById(id);
    if (meta < 0) return NULL;
    return loadCommonMeta(meta);
}

static MapEvent *findMapEvent(uint16_t id) {
    for (uint32_t i = 0; i < s_map.count; i++)
        if (s_map.events[i].id == id) return &s_map.events[i];
    return NULL;
}

// Operand helper: [operandType, operand] -> value (0 const, 1 variable).
static int32_t operandValue(GameState *s, int32_t type, int32_t operand) {
    return type == 0 ? operand : runtimeGetVariable(s, (uint16_t)operand);
}

// Character data for conditions/variables: -1 player, 0 this event, n event n.
static bool characterInfo(const Frame *f, int charId, int *x, int *y, int *dir) {
    if (charId < 0) { *x = s_playerX; *y = s_playerY; *dir = s_playerDir; return true; }
    const MapEvent *ev = findMapEvent(charId == 0 ? f->eventId : (uint16_t)charId);
    if (!ev) return false;
    *x = ev->x; *y = ev->y; *dir = ev->ch.dir ? ev->ch.dir : 2;
    return true;
}

static uint32_t buttonBit(const char *name) {
    static const struct { const char *n; uint32_t b; } map[] = {
        {"ok", EVB_OK}, {"cancel", EVB_CANCEL}, {"shift", EVB_SHIFT},
        {"down", EVB_DOWN}, {"left", EVB_LEFT}, {"right", EVB_RIGHT},
        {"up", EVB_UP}, {"pageup", EVB_PAGEUP}, {"pagedown", EVB_PAGEDOWN},
    };
    for (unsigned i = 0; name && i < sizeof(map) / sizeof(map[0]); i++)
        if (!strcmp(name, map[i].n)) return map[i].b;
    return 0;
}

static bool evalBranch(const Frame *f, const EventCommand *c, GameState *s) {
    if (c->paramCount < 1) return false;
    const int32_t *a = c->params;
    switch (a[0]) {
        case 0: return c->paramCount >= 3 && runtimeGetSwitch(s, (uint16_t)a[1]) == (a[2] == 0);
        case 1: {
            if (c->paramCount < 5) return false;
            int32_t l = runtimeGetVariable(s, (uint16_t)a[1]);
            int32_t r = operandValue(s, a[2], a[3]);
            switch (a[4]) {
                case 0: return l == r; case 1: return l >= r; case 2: return l <= r;
                case 3: return l > r;  case 4: return l < r;  case 5: return l != r;
            }
            return false;
        }
        case 2: { // self switch: [2, "A", 0=ON]
            if (!c->str || c->paramCount < 3 || c->str[0] < 'A' || c->str[0] > 'D') return false;
            bool on = runtimeGetSelfSwitch(s, f->mapId, f->eventId, c->str[0] - 'A');
            return on == (a[2] == 0);
        }
        case 3: { // timer: [3, seconds, 0 >= / 1 <=]
            if (c->paramCount < 3 || !s_timerActive) return false;
            int sec = s_timerFrames / 60;
            return a[2] == 0 ? (sec >= a[1]) : (sec <= a[1]);
        }
        case 4: { // actor: [4, actorId, subtype, value]
            if (c->paramCount < 3 || a[1] < 1 || a[1] > FH_MAX_ACTORS) return false;
            switch (a[2]) {
                case 0: return s->inParty[a[1]];
                case 1: return c->str && !strcmp(actorName(s, a[1]), c->str);
                case 2: return c->paramCount >= 4 && actorClassId(a[1]) == a[3];
                case 3: return c->paramCount >= 4 && battleActorHasSkill(s, a[1], a[3]);
                case 4: return c->paramCount >= 4 && battleActorHasWeapon(s, a[1], a[3]);
                case 5: return c->paramCount >= 4 && battleActorHasArmor(s, a[1], a[3]);
                case 6: return c->paramCount >= 4 && actorHasState(s, a[1], a[3]);
                default: return false;
            }
        }
        case 5: { // enemy: [5, index, 0 appeared / 1 state, stateId]
            if (c->paramCount < 3 || !battleActive()) return false;
            if (a[2] == 0) return battleEnemyAppeared(a[1]);
            if (a[2] == 1) return c->paramCount >= 4 && battleEnemyHasState(a[1], a[3]);
            return false;
        }
        case 6: { // character facing: [6, charId, dir]
            int x, y, d;
            return c->paramCount >= 3 && characterInfo(f, a[1], &x, &y, &d) && d == a[2];
        }
        case 11:  // button held: [11, "ok"]
            return (s_buttons & buttonBit(c->str)) != 0;
        case 7: { // gold: [7, amount, 0 >=, 1 <=, 2 <]
            if (c->paramCount < 3) return false;
            if (a[2] == 0) return s->gold >= a[1];
            if (a[2] == 1) return s->gold <= a[1];
            return s->gold < a[1];
        }
        case 8:  return c->paramCount >= 2 && runtimeGetOwned(s, DB_ITEM, a[1]) > 0;
        case 9:  return c->paramCount >= 2 && runtimeGetOwned(s, DB_WEAPON, a[1]) > 0;
        case 10: return c->paramCount >= 2 && runtimeGetOwned(s, DB_ARMOR, a[1]) > 0;
        default: return false;   // direction, button, script, vehicle, timer
    }
}

// Next command at `indent` with one of the given codes, scanning forward
// from `from`; stops (returns count) if the block closes first.
static uint32_t scanForward(const Frame *f, uint32_t from, int indent,
                            uint16_t a, uint16_t b, uint16_t c) {
    for (uint32_t i = from; i < f->count; i++) {
        const EventCommand *k = &f->cmds[i];
        if (k->indent < indent) return f->count;
        if (k->indent == indent && (k->code == a || k->code == b || k->code == c)) return i;
    }
    return f->count;
}

static void openMessage(const char *raw, const char *choices, int cancelType) {
    char formatted[2048];
    msgFormat(raw ? raw : "", formatted, sizeof(formatted),
              s_speaker, sizeof(s_speaker), s_state);
    msgReflow(formatted);
    s_msgLineCount = raw ? msgWrap(formatted, s_msgLines, FH_MSG_LINES) : 0;

    s_choiceCount = 0;
    if (choices) {
        const char *p = choices;
        while (*p && s_choiceCount < FH_MAX_CHOICES) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            char tmp[256], fmt[256];
            if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
            memcpy(tmp, p, len);
            tmp[len] = '\0';
            msgFormat(tmp, fmt, sizeof(fmt), NULL, 0, s_state);
            const char *over = scriptChoiceOverride(s_choiceCount);
            snprintf(s_choices[s_choiceCount], MSG_COLS + 1, "%.*s", MSG_COLS, over ? over : fmt);
            s_choiceCount++;
            if (!nl) break;
            p = nl + 1;
        }
    }
    s_choiceCursor = 0;
    while (s_choiceCursor < s_choiceCount && scriptChoiceDisabled(s_choiceCursor))
        s_choiceCursor++;
    if (s_choiceCursor >= s_choiceCount) s_choiceCursor = 0;
    s_choiceCancel = cancelType;
    s_msgOpen = true;
    s_msgOwner = I;
    I->wait = W_MESSAGE;
}

// Collects consecutive lines of `lineCode` starting at f->pc.
static void collectLines(Frame *f, uint16_t lineCode, char *out, size_t outSize) {
    size_t n = 0;
    out[0] = '\0';
    while (f->pc < f->count && f->cmds[f->pc].code == lineCode) {
        const char *line = f->cmds[f->pc].str ? f->cmds[f->pc].str : "";
        if (n && n + 1 < outSize) out[n++] = '\n';
        for (; *line && n + 1 < outSize; line++) out[n++] = *line;
        f->pc++;
    }
    out[n] = '\0';
}

static void changeOwned(GameState *s, DbKind kind, const EventCommand *c) {
    if (c->paramCount < 4) return;
    int32_t v = operandValue(s, c->params[2], c->params[3]);
    runtimeAddOwned(s, kind, c->params[0], c->params[1] == 0 ? v : -v);
}

static void controlVariables(GameState *s, const Frame *f, const EventCommand *c) {
    if (c->paramCount < 5) return;
    int32_t start = c->params[0], end = c->params[1], op = c->params[2], type = c->params[3];
    for (int32_t id = start; id <= end && id <= FH_MAX_ID; id++) {
        int32_t value = 0;
        if (type == 0 || type == 1) {
            value = operandValue(s, type, c->params[4]);
        } else if (type == 2 && c->paramCount >= 6) {   // random [min, max]
            int32_t lo = c->params[4], hi = c->params[5];
            if (hi < lo) { int32_t t = lo; lo = hi; hi = t; }
            value = lo + rngNext(hi - lo + 1);
        } else if (type == 3 && c->paramCount >= 6) {   // game data
            int32_t kind = c->params[4], p1 = c->params[5];
            if (kind == 0) value = runtimeGetOwned(s, DB_ITEM, p1);
            else if (kind == 1) value = runtimeGetOwned(s, DB_WEAPON, p1);
            else if (kind == 2) value = runtimeGetOwned(s, DB_ARMOR, p1);
            else if (kind == 3 && c->paramCount >= 7) {     // actor stats
                ActorState *ac = actorGet(s, p1);
                int which = c->params[6];
                if (ac) {
                    if (which == 0) value = ac->level;
                    else if (which == 1) value = ac->exp;
                    else if (which == 2) value = ac->hp;
                    else if (which == 3) value = ac->mp;
                    else if (which >= 4 && which <= 11) value = actorParam(s, p1, which - 4);
                    else if (which == 12) value = ac->tp;
                }
            }
            else if (kind == 5 && c->paramCount >= 7) {     // character x/y/dir
                int x, y, d;
                if (characterInfo(f, p1, &x, &y, &d)) {
                    int which = c->params[6];
                    value = which == 0 ? x : which == 1 ? y : which == 2 ? d : 0;
                }
            }
            else if (kind == 7 && p1 == 4) value = s->gold;  // other: gold
        }
        int32_t p[5] = { id, id, op, 0, value };
        runtimeExecuteCommand(s, 122, p, 5);
    }
}

// Actor commands: [designation 0 fixed / 1 variable, id (0 = whole party), ...]
// Calls fn for every target actor.
static void forActors(GameState *s, int32_t designation, int32_t id,
                      void (*fn)(GameState *, int, const EventCommand *),
                      const EventCommand *c) {
    int target = designation == 1 ? runtimeGetVariable(s, (uint16_t)id) : id;
    if (target == 0) {
        for (int a = 1; a <= FH_MAX_ACTORS; a++)
            if (s->inParty[a]) fn(s, a, c);
    } else if (target >= 1 && target <= FH_MAX_ACTORS) {
        fn(s, target, c);
    }
}

// [design, id, op 0 increase / 1 decrease, operandType, operand, (extra)]
static int32_t signedOperand(GameState *s, const EventCommand *c) {
    int32_t v = operandValue(s, c->params[3], c->params[4]);
    return c->params[2] == 0 ? v : -v;
}
static void doHp(GameState *s, int a, const EventCommand *c) {
    actorChangeHp(s, a, signedOperand(s, c), c->paramCount >= 6 && c->params[5]);
}
static void doMp(GameState *s, int a, const EventCommand *c)  { actorChangeMp(s, a, signedOperand(s, c)); }
static void doTp(GameState *s, int a, const EventCommand *c)  { actorChangeTp(s, a, signedOperand(s, c)); }
static void doExp(GameState *s, int a, const EventCommand *c) { actorChangeExp(s, a, signedOperand(s, c)); }
static void doLevel(GameState *s, int a, const EventCommand *c) { actorChangeLevel(s, a, signedOperand(s, c)); }
static void doRecover(GameState *s, int a, const EventCommand *c) { (void)c; actorRecoverAll(s, a); }
static void doState(GameState *s, int a, const EventCommand *c) {
    // [design, id, op 0 add / 1 remove, stateId]
    if (c->params[2] == 0) actorAddState(s, a, c->params[3]);
    else actorRemoveState(s, a, c->params[3]);
}
static void doParam(GameState *s, int a, const EventCommand *c) {
    // [design, id, param, op, operandType, operand]
    int32_t v = operandValue(s, c->params[4], c->params[5]);
    ActorState *ac = actorGet(s, a);
    if (ac && c->params[2] >= 0 && c->params[2] < 8)
        ac->plus[c->params[2]] += c->params[3] == 0 ? v : -v;
}

static void doSkill(GameState *s, int a, const EventCommand *c) {
    // [design, id, op 0 learn / 1 forget, skillId]
    ActorState *ac = actorGet(s, a);
    int sk = c->params[3];
    if (!ac || sk < 1 || sk >= 512) return;
    uint8_t bit = (uint8_t)(1 << (sk & 7));
    if (c->params[2] == 0) { ac->learned[sk >> 3] |= bit; ac->forgotten[sk >> 3] &= (uint8_t)~bit; }
    else { ac->forgotten[sk >> 3] |= bit; ac->learned[sk >> 3] &= (uint8_t)~bit; }
}

// Executes one command. Returns false when the frame stack changed in a
// way that should end the current step loop (e.g. a wait started).
static void step(GameState *s) {
    Frame *f = &I->stack[I->depth - 1];
    if (f->pc >= f->count) { I->depth--; return; }

    uint32_t at = f->pc;
    const EventCommand *c = &f->cmds[f->pc++];
    int ind = c->indent;

    // One message window / battle / transfer at a time: if another
    // interpreter holds it, try this command again next frame.
    bool needsMsg = c->code == 101 || c->code == 102 || c->code == 105;
    if ((needsMsg && s_msgOpen) ||
        (c->code == 301 && s_battleOwner) ||
        (c->code == 201 && s_xferOwner)) {
        f->pc = at;
        I->wait = W_FRAMES;
        I->waitFrames = 1;
        return;
    }

    switch (c->code) {
    case 101: {   // Show Text (+ following 401 lines, + an attached 102)
        char raw[2048];
        collectLines(f, 401, raw, sizeof(raw));
        if (f->pc < f->count && f->cmds[f->pc].code == 102) {
            const EventCommand *ch = &f->cmds[f->pc];
            I->choicePc = (int32_t)f->pc;
            f->pc++;
            openMessage(raw, ch->str, ch->paramCount > 1 ? ch->params[1] : -1);
        } else {
            openMessage(raw, NULL, -1);
        }
        break;
    }
    case 102:     // Show Choices without text
        I->choicePc = (int32_t)at;
        openMessage(NULL, c->str, c->paramCount > 1 ? c->params[1] : -1);
        break;
    case 402: case 403: {   // reached the end of a choice branch
        uint32_t j = scanForward(f, f->pc, ind, 404, 404, 404);
        f->pc = j < f->count ? j + 1 : f->count;
        break;
    }
    case 105: {   // Show Scrolling Text
        char raw[2048];
        collectLines(f, 405, raw, sizeof(raw));
        openMessage(raw, NULL, -1);
        break;
    }
    case 111: {   // Conditional Branch
        if (ind < 0 || ind >= FH_MAX_INDENT) break;
        bool r = evalBranch(f, c, s);
        f->branch[ind] = r;
        if (!r) {
            uint32_t j = scanForward(f, f->pc, ind, 411, 412, 412);
            f->pc = j < f->count ? j + 1 : f->count;
        }
        break;
    }
    case 411:     // Else
        if (ind >= 0 && ind < FH_MAX_INDENT && f->branch[ind]) {
            uint32_t j = scanForward(f, f->pc, ind, 412, 412, 412);
            f->pc = j < f->count ? j + 1 : f->count;
        }
        break;
    case 413: {   // Repeat Above: back to the matching Loop
        for (int32_t j = (int32_t)at - 1; j >= 0; j--) {
            if (f->cmds[j].indent == ind && f->cmds[j].code == 112) { f->pc = (uint32_t)j + 1; break; }
            if (f->cmds[j].indent < ind) break;
        }
        break;
    }
    case 113: {   // Break Loop: past the next Repeat at a shallower indent (or exit if none, matching MV)
        uint32_t nextPc = f->count;
        for (uint32_t j = f->pc; j < f->count; j++)
            if (f->cmds[j].code == 413 && f->cmds[j].indent < ind) { nextPc = j + 1; break; }
        f->pc = nextPc;
        break;
    }
    case 115:     // Exit Event Processing
        f->pc = f->count;
        break;
    case 117: {   // Common Event
        const MapEvent *ce = c->paramCount ? findCommon(c->params[0]) : NULL;
        if (ce && ce->pageCount)
            pushFrame(ce->pages[0].cmds, ce->pages[0].count, f->eventId);
        break;
    }
    case 119: {   // Jump to Label
        if (!c->str) break;
        for (uint32_t j = 0; j < f->count; j++)
            if (f->cmds[j].code == 118 && f->cmds[j].str && !strcmp(f->cmds[j].str, c->str)) {
                f->pc = j + 1;
                break;
            }
        break;
    }
    case 121:
        runtimeExecuteCommand(s, 121, c->params, c->paramCount);
        break;
    case 122:
        controlVariables(s, f, c);
        break;
    case 123:     // Self Switch ["A", 0=ON]
        if (c->str && c->str[0] >= 'A' && c->str[0] <= 'D' && c->paramCount >= 2 && f->eventId)
            runtimeSetSelfSwitch(s, f->mapId, f->eventId, c->str[0] - 'A', c->params[1] == 0);
        break;
    case 125:     // Change Gold [op, type, operand]
        if (c->paramCount >= 3) {
            int32_t v = operandValue(s, c->params[1], c->params[2]);
            s->gold += c->params[0] == 0 ? v : -v;
            if (s->gold < 0) s->gold = 0;
        }
        break;
    case 126: changeOwned(s, DB_ITEM, c); break;
    case 127: changeOwned(s, DB_WEAPON, c); break;
    case 128: changeOwned(s, DB_ARMOR, c); break;
    case 129:     // Change Party Member [actorId, 0 add / 1 remove, init]
        if (c->paramCount >= 2 && c->params[0] >= 1 && c->params[0] <= FH_MAX_ACTORS) {
            if (c->params[1] == 0) {
                if (c->paramCount >= 3 && c->params[2]) actorSetup(s, c->params[0]);
                runtimePartyAdd(s, c->params[0]);
            } else {
                runtimePartyRemove(s, c->params[0]);
            }
        }
        break;
    case 303:     // Name Input Processing [actorId, maxLength]
        if (c->paramCount >= 1 && !s_nameOwner) {
            s_nameActor = c->params[0];
            s_nameMax = c->paramCount >= 2 && c->params[1] > 0 ? c->params[1] : 8;
            s_nameOwner = I;
            I->wait = W_NAME;
        } else if (s_nameOwner) {          // another input is open: retry
            f->pc = at;
            I->wait = W_FRAMES;
            I->waitFrames = 1;
        }
        break;
    case 320:     // Change Name [actorId, name]
        if (c->paramCount >= 1) actorSetName(s, c->params[0], c->str ? c->str : "");
        break;
    case 322: {   // Change Actor Images [actorId, character, index, face, faceIdx, battler]
        if (c->paramCount < 3) break;
        char sheet[48];
        size_t n = 0;
        for (const char *q = c->str ? c->str : ""; *q && n + 1 < sizeof(sheet); q++) {
            char ch = *q;
            bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
            sheet[n++] = ok ? ch : '_';
        }
        sheet[n] = '\0';
        actorSetSprite(s, c->params[0], sheet, c->params[2]);
        break;
    }
    case 311: if (c->paramCount >= 5) forActors(s, c->params[0], c->params[1], doHp, c); break;
    case 312: if (c->paramCount >= 5) forActors(s, c->params[0], c->params[1], doMp, c); break;
    case 326: if (c->paramCount >= 5) forActors(s, c->params[0], c->params[1], doTp, c); break;
    case 313: if (c->paramCount >= 4) forActors(s, c->params[0], c->params[1], doState, c); break;
    case 314: if (c->paramCount >= 2) forActors(s, c->params[0], c->params[1], doRecover, c); break;
    case 315: if (c->paramCount >= 5) forActors(s, c->params[0], c->params[1], doExp, c); break;
    case 316: if (c->paramCount >= 5) forActors(s, c->params[0], c->params[1], doLevel, c); break;
    case 317: if (c->paramCount >= 6) forActors(s, c->params[0], c->params[1], doParam, c); break;
    case 318: if (c->paramCount >= 4) forActors(s, c->params[0], c->params[1], doSkill, c); break;
    case 201:     // Transfer Player [designation, map, x, y, dir, fade]
        if (c->paramCount >= 5) {
            bool byVar = c->params[0] == 1;
            s_xferMap = byVar ? runtimeGetVariable(s, (uint16_t)c->params[1]) : c->params[1];
            s_xferX   = byVar ? runtimeGetVariable(s, (uint16_t)c->params[2]) : c->params[2];
            s_xferY   = byVar ? runtimeGetVariable(s, (uint16_t)c->params[3]) : c->params[3];
            s_xferDir = c->params[4];
            I->wait = W_TRANSFER;
            s_xferOwner = I;
        }
        break;
    // --- battle-only commands (troop events): act on the current troop ---
    case 331:     // Change Enemy HP [index, op, operandType, operand, allowDeath]
        if (c->paramCount >= 4) {
            int32_t v = operandValue(s, c->params[2], c->params[3]);
            battleEnemyHp(c->params[0], c->params[1] == 0 ? v : -v,
                          c->paramCount >= 5 && c->params[4]);
        }
        break;
    case 332:     // Change Enemy MP
        if (c->paramCount >= 4) {
            int32_t v = operandValue(s, c->params[2], c->params[3]);
            battleEnemyMp(c->params[0], c->params[1] == 0 ? v : -v);
        }
        break;
    case 333:     // Change Enemy State [index, op 0 add / 1 remove, stateId]
        if (c->paramCount >= 3) battleEnemyState(c->params[0], c->params[1] == 0, c->params[2]);
        break;
    case 334: if (c->paramCount >= 1) battleEnemyRecover(c->params[0]); break;
    case 335: if (c->paramCount >= 1) battleEnemyAppear(c->params[0]); break;
    case 336: if (c->paramCount >= 2) battleEnemyTransform(c->params[0], c->params[1]); break;
    case 339:     // Force Action [subjectType, subjectId, skillId, targetIndex]
        if (c->paramCount >= 4)
            battleForceAction(c->params[0], c->params[1], c->params[2], c->params[3]);
        break;
    case 340: battleAbort(); break;
    case 352:     // Open Save Screen
        if (!s_saveOwner) {
            s_saveOwner = I;
            I->wait = W_SAVE;
        }
        break;
    case 205: {   // Set Move Route [charId, repeat, skippable, wait, "route"]
        if (c->paramCount < 4 || !c->str) break;
        if (c->params[0] < 0) {          // -1 = player (followers are not simulated)
            free(s_playerForced);
            size_t len = strlen(c->str);
            s_playerForced = malloc(len + 1);
            if (!s_playerForced) break;
            memcpy(s_playerForced, c->str, len + 1);
            s_playerForcedRepeat = c->params[1] != 0;
            s_playerForcedSkip = c->params[2] != 0;
            s_playerForcedIdx = 0;
            s_playerCh.routeWait = 0;
            s_playerCh.speed = s_playerCh.speed ? s_playerCh.speed : 4;
            s_playerCh.walkAnime = true;
            if (c->params[3] && !s_playerForcedRepeat) {
                I->wait = W_ROUTE;
                I->routeEv = NULL;
                I->routePlayer = true;
            }
            break;
        }
        MapEvent *ev = (f->mapId == s_map.mapId)
            ? findMapEvent(c->params[0] == 0 ? f->eventId : (uint16_t)c->params[0]) : NULL;
        if (!ev) break;
        free(ev->ch.forced);
        size_t len = strlen(c->str);
        ev->ch.forced = malloc(len + 1);
        if (!ev->ch.forced) break;
        memcpy(ev->ch.forced, c->str, len + 1);
        ev->ch.forcedRepeat = c->params[1] != 0;
        ev->ch.forcedSkip = c->params[2] != 0;
        ev->ch.forcedIdx = 0;
        ev->ch.routeWait = 0;
        if (c->params[3] && !ev->ch.forcedRepeat) {
            I->wait = W_ROUTE;
            I->routeEv = ev;
            I->routePlayer = false;
        }
        break;
    }
    case 203: {   // Set Event Location [charId, designation, x, y, dir]
        if (c->paramCount < 5 || f->mapId != s_map.mapId) break;
        MapEvent *ev = findMapEvent(c->params[0] == 0 ? f->eventId : (uint16_t)c->params[0]);
        if (!ev) break;
        int nx = c->params[2], ny = c->params[3];
        if (c->params[1] == 1) {
            nx = runtimeGetVariable(s, (uint16_t)c->params[2]);
            ny = runtimeGetVariable(s, (uint16_t)c->params[3]);
        } else if (c->params[1] == 2) {             // exchange with event
            MapEvent *o = findMapEvent(c->params[2] == 0 ? f->eventId : (uint16_t)c->params[2]);
            if (!o) break;
            nx = o->x; ny = o->y;
            o->x = ev->x; o->y = ev->y; o->ch.rx = o->x; o->ch.ry = o->y;
        }
        if (nx < 0 || ny < 0) break;
        ev->x = (uint16_t)nx; ev->y = (uint16_t)ny;
        ev->ch.rx = nx; ev->ch.ry = ny;
        if (c->params[4] && !ev->ch.dirFix) ev->ch.dir = (uint8_t)c->params[4];
        break;
    }
    case 214: {   // Erase Event
        MapEvent *ev = (f->eventId && f->mapId == s_map.mapId) ? findMapEvent(f->eventId) : NULL;
        if (ev) ev->erased = true;
        break;
    }
    case 124:     // Control Timer [0=start / 1=stop, seconds]
        if (c->paramCount >= 1) {
            if (c->params[0] == 0) {
                int sec = c->paramCount >= 2 ? c->params[1] : 0;
                s_timerFrames = sec > 0 ? sec * 60 : 0;
                s_timerActive = true;
            } else {
                s_timerActive = false;
                s_timerFrames = 0;
            }
        }
        break;
    case 134:     // Change Save Access [0=disable / 1=enable]
        if (c->paramCount >= 1) s_saveEnabled = (c->params[0] != 0);
        break;
    case 282:     // Change Tileset [tilesetId]; main swaps it before drawing
        if (c->paramCount >= 1 && c->params[0] > 0) s_tilesetRequest = c->params[0];
        break;
    case 216:     // Change Player Followers [0=show / 1=hide]
        if (c->paramCount >= 1) scriptSetFollowersVisible(c->params[0] == 0);
        break;
    case 217:     // Gather Followers: wait until the line is on the player (MV)
        if (!eventsBattleBusy()) {
            s_gatherRequest = true;
            I->wait = W_GATHER;
        }
        break;
    case 135:     // Change Menu Access [0=disable / 1=enable]
        if (c->paramCount >= 1) s_menuEnabled = (c->params[0] != 0);
        break;
    case 204: {   // Scroll Map [direction(2/4/6/8), distance(tiles), speed(1..6)]
        if (c->paramCount >= 3) {
            int d = c->params[0];
            int dist = c->params[1];
            int spd = c->params[2];
            if (dist > 0 && (d == 2 || d == 4 || d == 6 || d == 8)) {
                static const float kSpd[7] = { 1.0f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };
                s_scrollDir = d;
                s_scrollLeft = dist * 48;
                s_scrollSpeed = kSpd[spd < 1 ? 1 : (spd > 6 ? 6 : spd)];
            }
        }
        break;
    }
    case 236: {   // Set Weather Effect [type, power, duration, wait]
        int wtype = 0;
        if (c->str) {
            if (!strcmp(c->str, "rain")) wtype = 1;
            else if (!strcmp(c->str, "storm")) wtype = 2;
            else if (!strcmp(c->str, "snow")) wtype = 3;
        }
        int power = c->paramCount >= 2 ? c->params[1] : 0;
        if (power < 0) power = 0;
        if (power > 9) power = 9;
        if (wtype == 0) power = 0;
        int dur = c->paramCount >= 3 ? c->params[2] : 0;
        if (wtype != 0) s_weatherType = wtype;
        s_weatherTargetType = wtype;
        s_weatherTargetPower = (float)power;
        if (dur <= 0) {
            s_weatherType = wtype;
            s_weatherPower = (float)power;
            s_weatherDur = 0;
        } else {
            s_weatherDur = dur;
            if (c->paramCount >= 4 && c->params[3]) {
                I->wait = W_FRAMES;
                I->waitFrames = dur;
            }
        }
        break;
    }
    case 324:     // Change Nickname [actorId, nickname]
        if (c->paramCount >= 1 && c->str) {
            int aid = c->params[0];
            if (aid >= 1 && aid <= FH_MAX_ACTORS)
                snprintf(s_actorNick[aid], sizeof(s_actorNick[0]), "%s", c->str);
        }
        break;
    case 211:     // Change Transparency [0=transparent / 1=normal]
        if (c->paramCount >= 1) s_playerTransparent = (c->params[0] == 0);
        break;
    case 212: {   // Show Animation [characterId, animationId, wait]
        int animId = c->paramCount >= 2 ? c->params[1] : 0;
        int waitF = animId > 0 ? playAnimation(animId) : 0;
        if (c->paramCount >= 3 && c->params[2] && waitF > 0) {
            I->wait = W_FRAMES;
            I->waitFrames = waitF;
        }
        break;
    }
    case 337: {   // Show Battle Animation [enemyIndex, animationId, mirror]
        int animId = c->paramCount >= 2 ? c->params[1] : 0;
        if (animId > 0) playAnimation(animId);
        break;
    }
    case 221:     // Fadeout Screen
        s_fadeTarget = 255;
        s_fadeFrames = 24;
        I->wait = W_FRAMES;
        I->waitFrames = 24;
        break;
    case 222:     // Fadein Screen
        s_fadeTarget = 0;
        s_fadeFrames = 24;
        I->wait = W_FRAMES;
        I->waitFrames = 24;
        break;
    case 223:     // Tint Screen [[r,g,b,gray], duration, wait]
        for (int k = 0; k < 4; k++) s_tint[k] = c->sub[k];
        if (c->paramCount >= 3 && c->params[2] && c->params[1] > 0) {
            I->wait = W_FRAMES;
            I->waitFrames = c->params[1];
        }
        break;
    case 224:     // Flash Screen [[r,g,b,alpha], duration, wait]
        if (c->paramCount >= 2 && c->params[1] > 0) {
            triggerFlash(c->sub[0], c->sub[1], c->sub[2], c->sub[3], c->params[1]);
            if (c->paramCount >= 3 && c->params[2]) {
                I->wait = W_FRAMES;
                I->waitFrames = c->params[1];
            }
        }
        break;
    case 225:     // Shake Screen [power, speed, duration, wait]
        if (c->paramCount >= 3 && c->params[2] > 0) {
            s_shakePower = c->params[0] > 0 ? c->params[0] : 1;
            s_shakeSpeed = c->params[1] > 0 ? c->params[1] : 1;
            s_shakeLeft = c->params[2];
            s_shakePhase = 0.0f;
            if (c->paramCount >= 4 && c->params[3]) {
                I->wait = W_FRAMES;
                I->waitFrames = c->params[2];
            }
        }
        break;
    case 283:     // Change Battle Back [back1, back2]
        battleSetBacks(c->str ? c->str : "", c->str2 ? c->str2 : "");
        break;
    case 231: {   // Show Picture [id, name, origin, designation, x, y, sx, sy, opacity, blend]
        int id = c->params[0];
        if (id < 1 || id > FH_MAX_PICTURES || c->paramCount < 10) break;
        EventPicture *pic = &s_pics[id];
        memset(pic, 0, sizeof(*pic));
        snprintf(pic->name, sizeof(pic->name), "%s", c->str ? c->str : "");
        pic->used = pic->name[0] != '\0';
        pic->origin = c->params[2];
        bool byVar = c->params[3] == 1;
        pic->x = (float)(byVar ? runtimeGetVariable(s, (uint16_t)c->params[4]) : c->params[4]);
        pic->y = (float)(byVar ? runtimeGetVariable(s, (uint16_t)c->params[5]) : c->params[5]);
        pic->scaleX = (float)c->params[6];
        pic->scaleY = (float)c->params[7];
        pic->opacity = (float)c->params[8];
        pic->blend = c->params[9];
        break;
    }
    case 232: {   // Move Picture [id, -, origin, designation, x, y, sx, sy, opacity, blend, duration, wait]
        int id = c->params[0];
        if (id < 1 || id > FH_MAX_PICTURES || c->paramCount < 12) break;
        EventPicture *pic = &s_pics[id];
        bool byVar = c->params[3] == 1;
        pic->origin = c->params[2];
        pic->tx = (float)(byVar ? runtimeGetVariable(s, (uint16_t)c->params[4]) : c->params[4]);
        pic->ty = (float)(byVar ? runtimeGetVariable(s, (uint16_t)c->params[5]) : c->params[5]);
        pic->tsx = (float)c->params[6];
        pic->tsy = (float)c->params[7];
        pic->topacity = (float)c->params[8];
        pic->blend = c->params[9];
        pic->duration = c->params[10] > 0 ? c->params[10] : 1;
        if (c->params[11]) { I->wait = W_FRAMES; I->waitFrames = pic->duration; }
        break;
    }
    case 234: {   // Tint Picture [id, [r,g,b,gray], duration, wait]
        int id = c->params[0];
        if (id < 1 || id > FH_MAX_PICTURES || c->paramCount < 4) break;
        EventPicture *pic = &s_pics[id];
        for (int k = 0; k < 4; k++) pic->toneTarget[k] = c->sub[k];
        pic->toneDuration = c->params[2] > 0 ? c->params[2] : 1;
        if (c->params[3]) { I->wait = W_FRAMES; I->waitFrames = pic->toneDuration; }
        break;
    }
    case 235: {   // Erase Picture [id]
        int id = c->params[0];
        if (id >= 1 && id <= FH_MAX_PICTURES) memset(&s_pics[id], 0, sizeof(s_pics[id]));
        break;
    }
    case 230:     // Wait
        if (c->paramCount >= 1 && c->params[0] > 0) {
            I->wait = W_FRAMES;
            I->waitFrames = c->params[0];
        }
        break;
    case 301:     // Battle Processing [designation, troop, canEscape, canLose]
        if (c->paramCount >= 4) {
            s_battleTroop = c->params[0] == 1 ? runtimeGetVariable(s, (uint16_t)c->params[1])
                                              : c->params[1];
            s_battleEscape = c->params[2] != 0;
            s_battleLose = c->params[3] != 0;
            I->battlePc = (int32_t)at;
            I->wait = W_BATTLE;
            s_battleOwner = I;
        }
        break;
    case 601: case 602: case 603: {   // end of a battle-result branch
        uint32_t j = scanForward(f, f->pc, ind, 604, 604, 604);
        f->pc = j < f->count ? j + 1 : f->count;
        break;
    }
    case 353: case 354: {
        const Frame *root = &I->stack[0];
        bool common = root->owner && root->eventId == 0;
        snprintf(s_gameOverWho, sizeof(s_gameOverWho), "%s %u on map %u",
            common ? "common event" : "map event",
            root->owner ? root->owner->id : 0, s_map.mapId);
        s_gameOver = true;
        s_toTitle = (c->code == 354);
        I->depth = 0;
        break;
    }
    case 319:     // Change Equipment [actorId, slotId 1..5, itemId]
        if (c->paramCount >= 3)
            battleEventChangeEquip(s, c->params[0], c->params[1], c->params[2]);
        break;
    case 132:     // Change Battle BGM
    case 133:     // Change Victory ME
    case 139:     // Change Defeat ME
    case 241:     // Play BGM
    case 245:     // Play BGS
    case 249:     // Play ME
    case 250: {   // Play SE
        AudioSpec spec;
        memset(&spec, 0, sizeof(spec));
        snprintf(spec.name, sizeof(spec.name), "%s", c->str ? c->str : "");
        spec.volume = c->paramCount >= 1 ? c->params[0] : 90;
        spec.pitch = c->paramCount >= 2 ? c->params[1] : 100;
        spec.pan = c->paramCount >= 3 ? c->params[2] : 0;
        if (c->code == 241) audioPlayBgm(&spec);
        else if (c->code == 245) audioPlayBgs(&spec);
        else if (c->code == 249) audioPlayMe(&spec);
        else if (c->code == 250) audioPlaySe(&spec);
        else if (c->code == 132) audioSetBattleBgm(&spec);
        else if (c->code == 133) audioSetVictoryMe(&spec);
        else audioSetDefeatMe(&spec);
        break;
    }
    case 242:     // Fadeout BGM [seconds]
        audioFadeBgm(c->paramCount ? c->params[0] : 1);
        break;
    case 243:     // Save BGM
        audioSaveBgm();
        break;
    case 244:     // Replay BGM
        audioReplayBgm();
        break;
    case 246:     // Fadeout BGS [seconds]
        audioFadeBgs(c->paramCount ? c->params[0] : 1);
        break;
    case 251:     // Stop SE
        audioStopSe();
        break;
    case 355: {   // Script (+ following 655 lines)
        char raw[1024];
        size_t n = 0;
        const char *line = c->str ? c->str : "";
        for (; *line && n + 1 < sizeof(raw); line++) raw[n++] = *line;
        while (f->pc < f->count && f->cmds[f->pc].code == 655) {
            const char *more = f->cmds[f->pc].str ? f->cmds[f->pc].str : "";
            if (n + 1 < sizeof(raw)) raw[n++] = '\n';
            for (; *more && n + 1 < sizeof(raw); more++) raw[n++] = *more;
            f->pc++;
        }
        raw[n] = '\0';
        scriptExecute(s, raw);
        break;
    }
    case 655:
        break;
    case 356:     // Plugin Command
        if (c->str) {
            if (!strncmp(c->str, "GabText ", 8)) {
                snprintf(s_gabText, sizeof(s_gabText), "%s", c->str + 8);
            } else if (!strncmp(c->str, "ShowGab", 7) && s_gab && s_gabText[0]) {
                char fmt[256];
                msgFormat(s_gabText, fmt, sizeof(fmt), NULL, 0, s);
                s_gab(fmt);
            } else if (!strncmp(c->str, "ClearGab", 8)) {
                s_gabText[0] = '\0';
            } else {
                pluginExecute(s, c->str, f->mapId, f->eventId);
            }
        }
        break;
    default:      // 0, 108/408, 112, 118, 404, 412, 604, and unimplemented
        break;
    }
}

static void interpUpdate(Interp *in, GameState *s) {
    I = in;
    if (I->wait == W_ROUTE) {
        if (I->routePlayer && s_playerForced) return;
        if (I->routeEv && I->routeEv->ch.forced) return;
        I->wait = W_NONE;
        I->routeEv = NULL;
        I->routePlayer = false;
    }
    if (I->wait == W_FRAMES) {
        if (--I->waitFrames > 0) return;
        I->wait = W_NONE;
    }
    if (I->wait == W_GATHER) {
        if (s_gatherRequest || !followersGathered()) return;
        I->wait = W_NONE;
    }
    if (I->wait == W_MESSAGE) {
        if (s_msgOpen) return;
        I->wait = W_NONE;
        if (I->choicePc >= 0 && I->depth > 0) {
            Frame *f = &I->stack[I->depth - 1];
            uint32_t at = (uint32_t)I->choicePc;
            int ind = f->cmds[at].indent;
            I->choicePc = -1;
            if (s_choiceResult >= 0) {
                for (uint32_t j = at + 1; j < f->count; j++) {
                    const EventCommand *k = &f->cmds[j];
                    if (k->indent < ind) break;
                    if (k->indent != ind) continue;
                    if (k->code == 404) { f->pc = j + 1; break; }
                    bool match = (s_choiceResult == FH_MAX_CHOICES)
                        ? (k->code == 403)
                        : (k->code == 402 && k->paramCount && k->params[0] == s_choiceResult);
                    if (match) { f->pc = j + 1; break; }
                }
            }
        }
    }
    if (I->wait != W_NONE) return;   // battle / transfer: main loop answers

    int budget = 20000;             // guards against runaway loops
    while (I->depth > 0 && I->wait == W_NONE && budget-- > 0)
        step(s);
}

static void updatePictures(void);
static void updateCharacters(GameState *s);

// --- battle: common events started by skills/items (effect 44) ---
void eventsBattleCommon(int id) {
    const MapEvent *ce = findCommon(id);
    if (!ce || !ce->pageCount || ce->pages[0].count <= 1) return;
    Interp *saved = I;
    I = &s_battleInterp;
    pushFrame(ce->pages[0].cmds, ce->pages[0].count, 0);
    I = saved;
}

bool eventsBattleBusy(void) { return s_battleInterp.depth > 0; }

// Field: run a common event on the main interpreter (item effect 44).
void eventsStartCommon(int id) {
    const MapEvent *ce = findCommon(id);
    if (!ce || !ce->pageCount || ce->pages[0].count <= 1) return;
    Interp *saved = I;
    I = &s_main;
    pushFrame(ce->pages[0].cmds, ce->pages[0].count, 0);
    I = saved;
}

bool eventsLoadTroopEvents(const char *path) { return loadFile(path, &s_troopEv); }

static const MapEvent *findTroopEv(int troopId) {
    for (uint32_t i = 0; i < s_troopEv.count; i++)
        if (s_troopEv.events[i].id == troopId) return &s_troopEv.events[i];
    return NULL;
}

int eventsTroopPages(int troopId) {
    const MapEvent *t = findTroopEv(troopId);
    return t ? t->pageCount : 0;
}

bool eventsTroopPage(int troopId, int page, TroopPageCond *out) {
    const MapEvent *t = findTroopEv(troopId);
    if (!t || page < 0 || page >= t->pageCount) return false;
    const PageConditions *c = &t->pages[page].cond;
    out->turnEnding = c->turnEnding; out->turnValid = c->turnValid;
    out->turnA = c->turnA; out->turnB = c->turnB;
    out->enemyValid = c->enemyValid; out->enemyIndex = c->enemyIndex; out->enemyHp = c->enemyHp;
    out->actorValid = c->actorValid; out->actorId = c->actorId; out->actorHp = c->actorHp;
    out->switchValid = c->switchValid; out->switchId = c->switchId;
    out->span = c->span;
    out->empty = t->pages[page].count <= 1;
    return true;
}

void eventsTroopRun(int troopId, int page) {
    const MapEvent *t = findTroopEv(troopId);
    if (!t || page < 0 || page >= t->pageCount || t->pages[page].count <= 1) return;
    Interp *saved = I;
    I = &s_battleInterp;
    pushFrame(t->pages[page].cmds, t->pages[page].count, 0);
    I = saved;
}

void eventsBattleUpdate(GameState *s) {
    s_state = s;
    Interp *saved = I;
    interpUpdate(&s_battleInterp, s);
    I = saved;
    updatePictures();
}

// Runs a parallel interpreter for `ev` if its active page is parallel.
static void runParallel(Interp *in, MapEvent *ev, int page, bool isParallel,
                        uint16_t eventId, GameState *s) {
    if (!isParallel) {               // page changed away: drop the run
        if (in->page != -1 || in->depth) resetInterp(in);
        return;
    }
    if (in->page != page) {          // new page: fresh interpreter
        resetInterp(in);
        in->page = page;
    }
    if (in->depth == 0) {            // finished: start the list again
        const EventPage *pg = &ev->pages[page];
        if (pg->count <= 1) return;  // empty page: nothing to run
        I = in;
        startOwned(ev, pg, eventId);
    }
    interpUpdate(in, s);
}

void eventsUpdate(GameState *s) {
    s_state = s;
    if (s_gameOver) return;          // everything stops, like Scene_Gameover
    interpUpdate(&s_main, s);
    if (s_main.depth == 0 && s_oldMap.events)
        freeFile(&s_oldMap);

    for (uint32_t i = 0; s_mapPar && i < s_map.count; i++) {
        MapEvent *ev = &s_map.events[i];
        int p = activePage(ev, s);
        bool par = p >= 0 && ev->pages[p].cond.trigger == 4;
        runParallel(&s_mapPar[i], ev, p, par, ev->id, s);
    }
    for (uint32_t i = 0; s_commonPar && i < s_ceCount; i++) {
        bool want = !s_ceMeta[i].erased && s_ceMeta[i].trigger == 2 &&
                    runtimeGetSwitch(s, s_ceMeta[i].switchId);
        if (!want) {
            if (s_commonPar[i].page != -1 || s_commonPar[i].depth)
                resetInterp(&s_commonPar[i]);
            continue;
        }
        MapEvent *ce = loadCommonMeta((int)i);
        if (!ce) continue;
        bool par = ce->pageCount && !ce->erased &&
                   ce->pages[0].cond.trigger == 2 &&
                   runtimeGetSwitch(s, ce->pages[0].cond.switchId);
        runParallel(&s_commonPar[i], ce, 0, par, 0, s);
    }
    I = &s_main;
    updateCharacters(s);
    updatePictures();
    updateScreenFx();
}

// --- requests --------------------------------------------------------------

bool eventsPendingBattle(int *troopId, bool *canEscape, bool *canLose) {
    if (!s_battleOwner || s_battleOwner->wait != W_BATTLE) return false;
    *troopId = s_battleTroop; *canEscape = s_battleEscape; *canLose = s_battleLose;
    return true;
}

void eventsResolveBattle(int result) {
    if (!s_battleOwner) return;
    I = s_battleOwner;
    s_battleOwner = NULL;
    if (I->wait != W_BATTLE) { I = &s_main; return; }
    I->wait = W_NONE;
    if (I->depth == 0 || I->battlePc < 0) { I = &s_main; return; }
    Frame *f = &I->stack[I->depth - 1];
    uint32_t at = (uint32_t)I->battlePc;
    int ind = f->cmds[at].indent;
    I->battlePc = -1;
    uint32_t j = scanForward(f, at + 1, ind, (uint16_t)(601 + result), 604, 604);
    if (j < f->count) f->pc = j + 1;   // into the result branch, or past the end
    I = &s_main;
}

bool eventsPendingNameInput(int *actorId, int *maxLen) {
    if (!s_nameOwner || s_nameOwner->wait != W_NAME) return false;
    *actorId = s_nameActor;
    *maxLen = s_nameMax;
    return true;
}

void eventsNameInputDone(GameState *s, const char *name) {
    if (!s_nameOwner) return;
    if (name) actorSetName(s, s_nameActor, name);
    if (s_nameOwner->wait == W_NAME) s_nameOwner->wait = W_NONE;
    s_nameOwner = NULL;
}

bool eventsPendingTransfer(int *mapId, int *x, int *y, int *dir) {
    if (!s_xferOwner || s_xferOwner->wait != W_TRANSFER) return false;
    *mapId = s_xferMap; *x = s_xferX; *y = s_xferY; *dir = s_xferDir;
    return true;
}

void eventsTransferDone(void) {
    if (s_xferOwner && s_xferOwner->wait == W_TRANSFER) s_xferOwner->wait = W_NONE;
    s_xferOwner = NULL;
}

bool eventsPendingSave(void) {
    return s_saveOwner && s_saveOwner->wait == W_SAVE;
}

void eventsSaveDone(void) {
    if (s_saveOwner && s_saveOwner->wait == W_SAVE) s_saveOwner->wait = W_NONE;
    s_saveOwner = NULL;
}

// ===========================================================================
// 5b. Characters: map events moving on the map (Game_Event / Game_Character)
// ===========================================================================

static bool (*s_passFn)(int x, int y, int dir03);
void eventsSetPassability(bool (*fn)(int x, int y, int dir03)) { s_passFn = fn; }

static int mvToOur(int d) { return d == 4 ? 1 : d == 6 ? 2 : d == 8 ? 3 : 0; }
static int dxOf(int d) { return d == 4 ? -1 : d == 6 ? 1 : 0; }
static int dyOf(int d) { return d == 2 ? 1 : d == 8 ? -1 : 0; }

static bool startEvent(MapEvent *ev, int page);

static void setupCharPage(MapEvent *ev, int page) {
    CharState *c = &ev->ch;
    c->page = page;
    c->routeIdx = 0;
    c->routeWait = 0;
    c->stop = 0;
    if (page < 0) {
        c->img[0] = '\0';
        c->tileId = 0;
        c->route = NULL;
        c->through = true;
        return;
    }
    const PageConditions *pc = &ev->pages[page].cond;
    snprintf(c->img, sizeof(c->img), "%s", pc->imgName);
    c->imgIndex = pc->imgIndex;
    c->tileId = pc->tileId;
    c->origPattern = c->pattern = pc->imgPattern;
    if (!c->dirFix || ev->ch.page == -2) c->dir = pc->imgDir ? pc->imgDir : 2;
    c->dirFix = pc->dirFix;
    if (pc->imgDir) c->dir = pc->imgDir;
    c->speed = pc->moveSpeed ? pc->moveSpeed : 3;
    c->freq = pc->moveFreq ? pc->moveFreq : 3;
    c->walkAnime = pc->walkAnime;
    c->stepAnime = pc->stepAnime;
    c->through = pc->through;
    c->transparent = false;
    c->route = pc->route;
    c->routeRepeat = pc->routeRepeat;
    c->routeSkip = pc->routeSkip;
}

static bool charMoving(const MapEvent *ev) { return ev->ch.rx != ev->x || ev->ch.ry != ev->y; }

// Normal-priority, non-through event standing at (x, y), other than `self`.
static bool eventAt(int x, int y, const MapEvent *self, GameState *s) {
    for (uint32_t i = 0; i < s_map.count; i++) {
        const MapEvent *o = &s_map.events[i];
        if (o == self || o->x != x || o->y != y) continue;
        int p = activePage(o, s);
        if (p < 0 || o->ch.through) continue;
        if (o->pages[p].cond.priority == 1) return true;
    }
    return false;
}

static int eventPriority(const MapEvent *ev) {
    return ev->ch.page >= 0 ? ev->pages[ev->ch.page].cond.priority : 0;
}

// Event touch (trigger 2): bumping into the player starts the event.
static void checkTouch(MapEvent *ev, int x, int y) {
    if (eventsBusy() || x != s_playerX || y != s_playerY) return;
    int p = ev->ch.page;
    if (p < 0 || ev->pages[p].cond.trigger != 2 || eventPriority(ev) != 1) return;
    startEvent(ev, p);
}

static void setDir(MapEvent *ev, int d) {
    if (!ev->ch.dirFix && d) ev->ch.dir = (uint8_t)d;
}

static bool moveStraight(MapEvent *ev, int d, GameState *s) {
    int nx = ev->x + dxOf(d), ny = ev->y + dyOf(d);
    bool ok = true;
    if (!ev->ch.through) {
        if (s_passFn && !s_passFn(ev->x, ev->y, mvToOur(d))) ok = false;
        else if (eventPriority(ev) == 1 && nx == s_playerX && ny == s_playerY) ok = false;
        else if (eventAt(nx, ny, ev, s)) ok = false;
    }
    setDir(ev, d);
    if (ok) {
        ev->x = (uint16_t)nx;
        ev->y = (uint16_t)ny;
    } else {
        checkTouch(ev, nx, ny);
    }
    return ok;
}

static bool moveToward(MapEvent *ev, int tx, int ty, bool away, GameState *s) {
    int sx = ev->x - tx, sy = ev->y - ty;
    if (away) { sx = -sx; sy = -sy; }
    int h = sx > 0 ? 4 : 6, v = sy > 0 ? 8 : 2;
    if (abs(sx) > abs(sy)) {
        if (moveStraight(ev, h, s)) return true;
        return sy != 0 && moveStraight(ev, v, s);
    }
    if (sy != 0) {
        if (moveStraight(ev, v, s)) return true;
        return sx != 0 && moveStraight(ev, h, s);
    }
    return false;
}

static void turnToward(MapEvent *ev, int tx, int ty, bool away) {
    int sx = ev->x - tx, sy = ev->y - ty;
    if (away) { sx = -sx; sy = -sy; }
    if (abs(sx) > abs(sy)) setDir(ev, sx > 0 ? 4 : 6);
    else if (sy != 0) setDir(ev, sy > 0 ? 8 : 2);
}

static int turnRight90(int d) { return d == 2 ? 4 : d == 4 ? 8 : d == 6 ? 2 : 6; }
static int turnLeft90(int d)  { return d == 2 ? 6 : d == 4 ? 2 : d == 6 ? 8 : 4; }
static int reverseDir(int d)  { return 10 - d; }

// Runs one move-route command at *offset in `route`. Returns true if the
// route reached its end (and does not repeat).
static bool routeStep(MapEvent *ev, const char *route, int *offset, bool repeat,
                      bool skippable, GameState *s) {
    CharState *c = &ev->ch;
    if (c->routeWait > 0) { c->routeWait--; return false; }
    if (!route || !route[*offset]) {
        if (repeat && route && route[0]) *offset = 0;
        return !repeat || !route || !route[0];
    }
    const char *cmd = route + *offset;
    int code = atoi(cmd);
    const char *f1 = strchr(cmd, ':');
    const char *f2 = f1 ? strchr(f1 + 1, ':') : NULL;
    int p0 = f1 ? atoi(f1 + 1) : 0, p1 = f2 ? atoi(f2 + 1) : 0;
    bool ok = true;

    switch (code) {
        case 1: ok = moveStraight(ev, 2, s); break;
        case 2: ok = moveStraight(ev, 4, s); break;
        case 3: ok = moveStraight(ev, 6, s); break;
        case 4: ok = moveStraight(ev, 8, s); break;
        case 5: ok = moveStraight(ev, 2, s) || moveStraight(ev, 4, s); break;   // diagonals:
        case 6: ok = moveStraight(ev, 2, s) || moveStraight(ev, 6, s); break;   // approximated
        case 7: ok = moveStraight(ev, 8, s) || moveStraight(ev, 4, s); break;
        case 8: ok = moveStraight(ev, 8, s) || moveStraight(ev, 6, s); break;
        case 9: ok = moveStraight(ev, 2 + rngNext(4) * 2, s); break;
        case 10: ok = moveToward(ev, s_playerX, s_playerY, false, s); break;
        case 11: ok = moveToward(ev, s_playerX, s_playerY, true, s); break;
        case 12: ok = moveStraight(ev, c->dir, s); break;
        case 13: { bool fix = c->dirFix; c->dirFix = true;
                   ok = moveStraight(ev, reverseDir(c->dir), s); c->dirFix = fix; break; }
        case 14: ev->x = (uint16_t)(ev->x + p0); ev->y = (uint16_t)(ev->y + p1);
                 c->rx = ev->x; c->ry = ev->y; break;                       // jump (instant)
        case 15: c->routeWait = p0 > 0 ? p0 - 1 : 0; break;
        case 16: setDir(ev, 2); break;
        case 17: setDir(ev, 4); break;
        case 18: setDir(ev, 6); break;
        case 19: setDir(ev, 8); break;
        case 20: setDir(ev, turnRight90(c->dir)); break;
        case 21: setDir(ev, turnLeft90(c->dir)); break;
        case 22: setDir(ev, reverseDir(c->dir)); break;
        case 23: setDir(ev, rngNext(2) ? turnRight90(c->dir) : turnLeft90(c->dir)); break;
        case 24: setDir(ev, 2 + rngNext(4) * 2); break;
        case 25: turnToward(ev, s_playerX, s_playerY, false); break;
        case 26: turnToward(ev, s_playerX, s_playerY, true); break;
        case 27: runtimeSetSwitch(s, (uint16_t)p0, true); break;
        case 28: runtimeSetSwitch(s, (uint16_t)p0, false); break;
        case 29: c->speed = (uint8_t)p0; break;
        case 30: c->freq = (uint8_t)p0; break;
        case 31: c->walkAnime = true; break;
        case 32: c->walkAnime = false; break;
        case 33: c->stepAnime = true; break;
        case 34: c->stepAnime = false; break;
        case 35: c->dirFix = true; break;
        case 36: c->dirFix = false; break;
        case 37: c->through = true; break;
        case 38: c->through = false; break;
        case 39: c->transparent = true; break;
        case 40: c->transparent = false; break;
        case 41: {                          // change image [name, index]
            char name[48] = "";
            if (f1) {
                const char *e = f2 ? f2 : f1 + 1 + strlen(f1 + 1);
                size_t n = (size_t)(e - (f1 + 1));
                if (n >= sizeof(name)) n = sizeof(name) - 1;
                memcpy(name, f1 + 1, n);
                name[n] = '\0';
            }
            snprintf(c->img, sizeof(c->img), "%s", strcmp(name, "-") ? name : "");
            c->imgIndex = (uint8_t)p1;
            c->tileId = 0;
            break;
        }
        default: break;                     // opacity, blend, sound, script
    }

    if (ok || skippable) {
        const char *next = strchr(cmd, ';');
        *offset = next ? (int)(next + 1 - route) : (int)strlen(route);
        if (!route[*offset]) {
            if (repeat) *offset = 0;
            else return true;
        }
    }
    return false;
}

static bool lockedByMain(const MapEvent *ev) {
    return s_main.depth > 0 && s_main.stack[0].owner == ev;
}

static void updateCharacter(MapEvent *ev, GameState *s) {
    CharState *c = &ev->ch;
    int page = activePage(ev, s);
    if (page != c->page) setupCharPage(ev, page);
    if (page < 0) return;

    // Walk the real position toward the tile position.
    float dist = (float)(1 << (c->speed > 6 ? 6 : c->speed)) / 256.0f;
    if (c->rx < ev->x) { c->rx += dist; if (c->rx > ev->x) c->rx = ev->x; }
    if (c->rx > ev->x) { c->rx -= dist; if (c->rx < ev->x) c->rx = ev->x; }
    if (c->ry < ev->y) { c->ry += dist; if (c->ry > ev->y) c->ry = ev->y; }
    if (c->ry > ev->y) { c->ry -= dist; if (c->ry < ev->y) c->ry = ev->y; }
    bool moving = charMoving(ev);

    // Step animation (MV updateAnimation).
    int wait = (9 - c->speed) * 3;
    if (moving && c->walkAnime) c->anim += 1.5f;
    else if (c->stepAnime || c->pattern != c->origPattern) c->anim += 1.0f;
    if (c->anim >= wait) {
        if (!c->stepAnime && c->stop > 0) c->pattern = c->origPattern;
        else c->pattern = (uint8_t)((c->pattern + 1) % 4);
        c->anim = 0;
    }

    if (moving) { c->stop = 0; return; }
    c->stop++;

    if (c->forced) {                                   // Set Move Route
        if (routeStep(ev, c->forced, &c->forcedIdx, c->forcedRepeat, c->forcedSkip, s)) {
            free(c->forced);
            c->forced = NULL;
        }
        return;
    }
    if (lockedByMain(ev)) { c->stop = 0; return; }

    // Autonomous movement only near the screen, after the frequency wait.
    if (abs(ev->x - s_playerX) > 10 || abs(ev->y - s_playerY) > 8) return;
    if (c->stop <= 30 * (5 - c->freq)) return;
    switch (ev->pages[page].cond.moveType) {
        case 1: moveStraight(ev, 2 + rngNext(4) * 2, s); break;           // random
        case 2:                                                           // approach
            if (abs(ev->x - s_playerX) + abs(ev->y - s_playerY) >= 20) {
                moveStraight(ev, 2 + rngNext(4) * 2, s);
            } else switch (rngNext(6)) {
                case 4: moveStraight(ev, 2 + rngNext(4) * 2, s); break;
                case 5: moveStraight(ev, c->dir, s); break;
                default: moveToward(ev, s_playerX, s_playerY, false, s); break;
            }
            break;
        case 3:                                                           // custom
            routeStep(ev, c->route, &c->routeIdx, c->routeRepeat, c->routeSkip, s);
            break;
        default: break;
    }
    c->stop = 0;
}

static bool playerMoveStraight(int d) {
    int nx = s_playerX + dxOf(d), ny = s_playerY + dyOf(d);
    bool ok = true;
    if (!s_playerCh.through) {
        if (s_passFn && !s_passFn(s_playerX, s_playerY, mvToOur(d))) ok = false;
        else {
            // Same-as-characters events block the player unless they are through.
            for (uint32_t i = 0; i < s_map.count; i++) {
                const MapEvent *o = &s_map.events[i];
                if (o->erased || o->x != nx || o->y != ny || o->ch.through) continue;
                if (o->ch.page >= 0 && o->pages[o->ch.page].cond.priority == 1) { ok = false; break; }
            }
        }
    }
    if (!s_playerCh.dirFix) s_playerDir = d;
    s_playerCh.dir = (uint8_t)s_playerDir;
    if (ok) {
        s_playerX = nx;
        s_playerY = ny;
        s_playerPulled = true;
    }
    return ok;
}

// One step of the player's forced route. Mirrors routeStep for map events.
static void updatePlayerRoute(GameState *s) {
    CharState *c = &s_playerCh;
    if (!c->speed) c->speed = 4;
    float dist = (float)(1 << (c->speed > 6 ? 6 : c->speed)) / 256.0f;
    if (c->rx < s_playerX) { c->rx += dist; if (c->rx > s_playerX) c->rx = (float)s_playerX; }
    if (c->rx > s_playerX) { c->rx -= dist; if (c->rx < s_playerX) c->rx = (float)s_playerX; }
    if (c->ry < s_playerY) { c->ry += dist; if (c->ry > s_playerY) c->ry = (float)s_playerY; }
    if (c->ry > s_playerY) { c->ry -= dist; if (c->ry < s_playerY) c->ry = (float)s_playerY; }
    bool moving = c->rx != (float)s_playerX || c->ry != (float)s_playerY;
    int wait = (9 - c->speed) * 3;
    if (moving && c->walkAnime) c->anim += 1.5f;
    if (c->anim >= wait) { c->pattern = (uint8_t)((c->pattern + 1) % 4); c->anim = 0; }
    if (moving || !s_playerForced) return;

    if (c->routeWait > 0) { c->routeWait--; return; }
    const char *route = s_playerForced;
    if (!route[s_playerForcedIdx]) {
        if (s_playerForcedRepeat && route[0]) s_playerForcedIdx = 0;
        else { free(s_playerForced); s_playerForced = NULL; return; }
    }
    const char *cmd = route + s_playerForcedIdx;
    int code = atoi(cmd);
    const char *f1 = strchr(cmd, ':');
    const char *f2 = f1 ? strchr(f1 + 1, ':') : NULL;
    int p0 = f1 ? atoi(f1 + 1) : 0;
    bool ok = true;
    switch (code) {
        case 1: ok = playerMoveStraight(2); break;
        case 2: ok = playerMoveStraight(4); break;
        case 3: ok = playerMoveStraight(6); break;
        case 4: ok = playerMoveStraight(8); break;
        case 5: ok = playerMoveStraight(2) || playerMoveStraight(4); break;
        case 6: ok = playerMoveStraight(2) || playerMoveStraight(6); break;
        case 7: ok = playerMoveStraight(8) || playerMoveStraight(4); break;
        case 8: ok = playerMoveStraight(8) || playerMoveStraight(6); break;
        case 9: ok = playerMoveStraight(2 + rngNext(4) * 2); break;
        case 12: ok = playerMoveStraight(s_playerDir); break;
        case 13: ok = playerMoveStraight(reverseDir(s_playerDir)); break;
        case 14:
            s_playerX += p0; s_playerY += f2 ? atoi(f2 + 1) : 0;
            c->rx = (float)s_playerX; c->ry = (float)s_playerY;
            s_playerPulled = true;
            break;
        case 15: c->routeWait = p0 > 0 ? p0 - 1 : 0; break;
        case 16: if (!c->dirFix) s_playerDir = 2; break;
        case 17: if (!c->dirFix) s_playerDir = 4; break;
        case 18: if (!c->dirFix) s_playerDir = 6; break;
        case 19: if (!c->dirFix) s_playerDir = 8; break;
        case 20: if (!c->dirFix) s_playerDir = turnRight90(s_playerDir); break;
        case 21: if (!c->dirFix) s_playerDir = turnLeft90(s_playerDir); break;
        case 22: if (!c->dirFix) s_playerDir = reverseDir(s_playerDir); break;
        case 25: case 26: break;
        case 27: runtimeSetSwitch(s, (uint16_t)p0, true); break;
        case 28: runtimeSetSwitch(s, (uint16_t)p0, false); break;
        case 29: c->speed = (uint8_t)p0; break;
        case 30: c->freq = (uint8_t)p0; break;
        case 31: c->walkAnime = true; break;
        case 32: c->walkAnime = false; break;
        case 35: c->dirFix = true; break;
        case 36: c->dirFix = false; break;
        case 37: c->through = true; break;
        case 38: c->through = false; break;
        case 39: c->transparent = true; break;
        case 40: c->transparent = false; break;
        default: break;
    }
    c->dir = (uint8_t)s_playerDir;
    if (ok || s_playerForcedSkip) {
        const char *next = strchr(cmd, ';');
        s_playerForcedIdx = next ? (int)(next + 1 - route) : (int)strlen(route);
        if (!route[s_playerForcedIdx]) {
            if (s_playerForcedRepeat) s_playerForcedIdx = 0;
            else { free(s_playerForced); s_playerForced = NULL; }
        }
    }
}

static void updateCharacters(GameState *s) {
    for (uint32_t i = 0; i < s_map.count; i++) updateCharacter(&s_map.events[i], s);
    updatePlayerRoute(s);
}

int eventsSprites(EventSprite *out, int max) {
    int n = 0;
    for (uint32_t i = 0; i < s_map.count && n < max; i++) {
        const MapEvent *ev = &s_map.events[i];
        const CharState *c = &ev->ch;
        if (c->page < 0 || ev->erased || c->transparent) continue;
        if (!c->img[0] && !c->tileId) continue;
        EventSprite *e = &out[n++];
        e->img = c->img;
        e->index = c->imgIndex;
        e->dir = mvToOur(c->dir);
        e->pattern = c->pattern < 3 ? c->pattern : 1;
        e->tileId = c->tileId;
        e->x = c->rx;
        e->y = c->ry;
        e->priority = eventPriority(ev);
    }
    return n;
}

// ===========================================================================
// 6. Triggers
// ===========================================================================

static const int TDX[4] = { 0, -1, 1, 0 };   // 0 down 1 left 2 right 3 up
static const int TDY[4] = { 1, 0, 0, -1 };

static bool startEvent(MapEvent *ev, int page) {
    const EventPage *pg = &ev->pages[page];
    // RPG Maker (Game_Event.start) ignores pages whose list is only the
    // closing end marker; starting them would freeze the player forever
    // on empty autorun pages.
    if (pg->count <= 1) return false;
    // MV "lock": the event turns to face the player when it starts.
    if (pg->cond.trigger <= 2) turnToward(ev, s_playerX, s_playerY, false);
    return startOwned(ev, pg, ev->id);
}

// Starts the first event at (x, y) whose active page matches.
// samePriority: true = only priority 1, false = only priority 0/2.
static bool triggerAt(int x, int y, bool samePriority, uint32_t triggerMask, GameState *s) {
    if (eventsBusy()) return false;
    for (uint32_t i = 0; i < s_map.count; i++) {
        MapEvent *ev = &s_map.events[i];
        if (ev->x != x || ev->y != y) continue;
        int p = activePage(ev, s);
        if (p < 0) continue;
        const PageConditions *c = &ev->pages[p].cond;
        if ((c->priority == 1) != samePriority) continue;
        if (!(triggerMask & (1u << c->trigger))) continue;
        if (startEvent(ev, p)) return true;
    }
    return false;
}

bool eventsTriggerAction(int px, int py, int dir, GameState *s) {
    if (triggerAt(px, py, false, 1u << 0, s)) return true;
    return triggerAt(px + TDX[dir & 3], py + TDY[dir & 3], true, 1u << 0, s);
}

bool eventsTriggerTouchHere(int px, int py, GameState *s) {
    return triggerAt(px, py, false, (1u << 1) | (1u << 2), s);
}

bool eventsTriggerTouchThere(int px, int py, int dir, GameState *s) {
    return triggerAt(px + TDX[dir & 3], py + TDY[dir & 3], true, (1u << 1) | (1u << 2), s);
}

void eventsCheckAutorun(GameState *s) {
    if (eventsBusy() || s_gameOver) return;
    for (uint32_t i = 0; i < s_map.count; i++) {
        MapEvent *ev = &s_map.events[i];
        int p = activePage(ev, s);
        if (p >= 0 && ev->pages[p].cond.trigger == 3 && startEvent(ev, p)) return;
    }
    for (uint32_t i = 0; i < s_ceCount; i++) {
        if (s_ceMeta[i].erased || s_ceMeta[i].trigger != 1) continue;
        if (!runtimeGetSwitch(s, s_ceMeta[i].switchId)) continue;
        MapEvent *ce = loadCommonMeta((int)i);
        if (!ce || !ce->pageCount || ce->erased) continue;
        if (ce->pages[0].count > 1) {
            startOwned(ce, &ce->pages[0], 0);
            return;
        }
    }
}

bool eventsBlocking(int x, int y, GameState *s) {
    for (uint32_t i = 0; i < s_map.count; i++) {
        MapEvent *ev = &s_map.events[i];
        if (ev->x != x || ev->y != y) continue;
        int p = activePage(ev, s);
        if (p < 0) continue;
        const PageConditions *c = &ev->pages[p].cond;
        bool through = (ev->ch.page == p) ? ev->ch.through : c->through;
        if (c->priority == 1 && !through) return true;
    }
    return false;
}

// ===========================================================================
// 7. Message window
// ===========================================================================

bool eventsMessageOpen(void) { return s_msgOpen; }

int eventsMessageLines(const char **lines, int maxLines) {
    int n = s_msgLineCount < maxLines ? s_msgLineCount : maxLines;
    for (int i = 0; i < n; i++) lines[i] = s_msgLines[i];
    return n;
}

const char *eventsMessageSpeaker(void) { return s_speaker; }
int eventsChoiceCount(void) { return s_choiceCount; }
const char *eventsChoiceText(int i) { return (i >= 0 && i < s_choiceCount) ? s_choices[i] : ""; }
int eventsChoiceCursor(void) { return s_choiceCursor; }
bool eventsEventTile(int eventId, int *x, int *y) {
    const MapEvent *ev = findMapEvent((uint16_t)eventId);
    if (!ev || ev->erased) return false;
    if (x) *x = (int)ev->ch.rx;
    if (y) *y = (int)ev->ch.ry;
    if (ev->ch.page < 0) { if (x) *x = ev->x; if (y) *y = ev->y; }
    return true;
}

void eventsMessageInput(bool up, bool down, bool confirm, bool cancel) {
    if (!s_msgOpen) return;
    if (s_choiceCount == 0) {
        if (confirm || cancel) { s_msgOpen = false; s_choiceResult = -1; }
        return;
    }
    if (up)   s_choiceCursor = (s_choiceCursor + s_choiceCount - 1) % s_choiceCount;
    if (down) s_choiceCursor = (s_choiceCursor + 1) % s_choiceCount;
    if ((up || down) && scriptChoiceDisabled(s_choiceCursor)) {
        int guard = 0;
        while (scriptChoiceDisabled(s_choiceCursor) && guard++ < s_choiceCount)
            s_choiceCursor = (s_choiceCursor + (down ? 1 : s_choiceCount - 1)) % s_choiceCount;
    }
    if (confirm) {
        if (scriptChoiceDisabled(s_choiceCursor)) return;
        s_choiceResult = s_choiceCursor;
        s_msgOpen = false;
        scriptClearChoiceMods();
    } else if (cancel && s_choiceCancel >= 0) {
        // cancelType == choice count means "Branch" (the 403 block).
        s_choiceResult = (s_choiceCancel >= s_choiceCount) ? FH_MAX_CHOICES : s_choiceCancel;
        s_msgOpen = false;
        scriptClearChoiceMods();
    }
}

// ===========================================================================
// 8. Self-tests: build tiny command lists and run them.
// ===========================================================================

static GameState s_t;   // large; keep off the stack

static EventCommand mk(uint16_t code, int16_t indent, const int32_t *p, int n, const char *str) {
    EventCommand c;
    memset(&c, 0, sizeof(c));
    c.code = code; c.indent = indent; c.paramCount = (uint8_t)n;
    for (int i = 0; i < n; i++) c.params[i] = p[i];
    c.str = (char *)str;
    return c;
}

#define P(...) (const int32_t[]){__VA_ARGS__}, (int)(sizeof((const int32_t[]){__VA_ARGS__}) / sizeof(int32_t))

static void runAll(EventCommand *cmds, int n) {
    I->depth = 0; I->wait = W_NONE; s_msgOpen = false; I->choicePc = -1;
    pushFrame(cmds, (uint16_t)n, 1);
    for (int guard = 0; guard < 100 && I->depth > 0; guard++) {
        eventsUpdate(&s_t);
        if (s_msgOpen) eventsMessageInput(false, false, true, false);
    }
}

static int32_t V(int id) { return runtimeGetVariable(&s_t, (uint16_t)id); }

bool eventsRunSelfTests(int *passed, int *total) {
    int ok = 0, all = 0;
    #define CHECK(cond) do { all++; if (cond) ok++; } while (0)

    // If false -> Else; code 0 inside a branch body must not stop the page.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(111, 0, P(0, 5, 0), NULL),        // if switch 5 ON (it's OFF)
            mk(122, 1, P(1, 1, 0, 0, 10), NULL),
            mk(0,   1, P(0), NULL),
            mk(411, 0, P(0), NULL),
            mk(122, 1, P(1, 1, 0, 0, 20), NULL),
            mk(0,   1, P(0), NULL),
            mk(412, 0, P(0), NULL),
            mk(122, 0, P(2, 2, 0, 0, 7), NULL),  // after the branch
            mk(0,   0, P(0), NULL),
        };
        runAll(l, 9);
        CHECK(V(1) == 20 && V(2) == 7);
    }
    // Loop with break after 3 iterations.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(112, 0, P(0), NULL),
            mk(122, 1, P(3, 3, 1, 0, 1), NULL),  // v3 += 1
            mk(111, 1, P(1, 3, 0, 3, 1), NULL),  // if v3 >= 3
            mk(113, 2, P(0), NULL),
            mk(0,   2, P(0), NULL),
            mk(412, 1, P(0), NULL),
            mk(0,   1, P(0), NULL),
            mk(413, 0, P(0), NULL),
            mk(122, 0, P(4, 4, 0, 0, 1), NULL),
            mk(0,   0, P(0), NULL),
        };
        runAll(l, 10);
        CHECK(V(3) == 3 && V(4) == 1);
    }
    // Label jump skips a command.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(119, 0, P(0), "end"),
            mk(122, 0, P(5, 5, 0, 0, 99), NULL),
            mk(118, 0, P(0), "end"),
            mk(122, 0, P(6, 6, 0, 0, 1), NULL),
            mk(0,   0, P(0), NULL),
        };
        runAll(l, 5);
        CHECK(V(5) == 0 && V(6) == 1);
    }
    // Choices: confirm picks choice 0's branch only.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(101, 0, P(0, 0, 0, 2), NULL),
            mk(401, 0, P(0), "Test line"),
            mk(102, 0, P(0, -1, 0, 2, 0), "Yes\nNo"),
            mk(402, 0, P(0), "Yes"),
            mk(122, 1, P(7, 7, 0, 0, 1), NULL),
            mk(0,   1, P(0), NULL),
            mk(402, 0, P(1), "No"),
            mk(122, 1, P(7, 7, 0, 0, 2), NULL),
            mk(0,   1, P(0), NULL),
            mk(404, 0, P(0), NULL),
            mk(122, 0, P(8, 8, 0, 0, 1), NULL),
            mk(0,   0, P(0), NULL),
        };
        runAll(l, 12);
        CHECK(V(7) == 1 && V(8) == 1);
    }
    // Self switch set + branch on it; Change Items adds to inventory.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(123, 0, P(0, 0), "A"),
            mk(111, 0, P(2, 0, 0), "A"),
            mk(126, 1, P(3, 0, 0, 2), NULL),     // +2 of item 3
            mk(0,   1, P(0), NULL),
            mk(412, 0, P(0), NULL),
            mk(0,   0, P(0), NULL),
        };
        runAll(l, 6);
        CHECK(runtimeGetOwned(&s_t, DB_ITEM, 3) == 2);
        CHECK(runtimeGetSelfSwitch(&s_t, s_map.mapId, 1, 0));
        runtimeSetSelfSwitch(&s_t, s_map.mapId, 1, 0, false);
        CHECK(!runtimeGetSelfSwitch(&s_t, s_map.mapId, 1, 0));
    }
    // Battle result branch: lose -> 603 branch.
    runtimeInit(&s_t);
    {
        EventCommand l[] = {
            mk(301, 0, P(0, 1, 1, 1), NULL),
            mk(601, 0, P(0), NULL),
            mk(122, 1, P(9, 9, 0, 0, 1), NULL),
            mk(0,   1, P(0), NULL),
            mk(603, 0, P(0), NULL),
            mk(122, 1, P(9, 9, 0, 0, 3), NULL),
            mk(0,   1, P(0), NULL),
            mk(604, 0, P(0), NULL),
            mk(0,   0, P(0), NULL),
        };
        I->depth = 0; I->wait = W_NONE;
        pushFrame(l, 9, 1);
        eventsUpdate(&s_t);
        int troop; bool esc, lose;
        bool pending = eventsPendingBattle(&troop, &esc, &lose);
        eventsResolveBattle(2);
        for (int g = 0; g < 10 && I->depth; g++) eventsUpdate(&s_t);
        CHECK(pending && troop == 1 && V(9) == 3);
    }

    I->depth = 0; I->wait = W_NONE; s_msgOpen = false;
    runtimeInit(&s_t);
    if (passed) *passed = ok;
    if (total) *total = all;
    return ok == all;
}
