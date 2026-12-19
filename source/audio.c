// Streaming BGM/BGS/ME/SE for the 3DS port. The MV command state lives
// here on every platform; ndsp + WAV/OGG decode is compiled only for 3DS.
#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __3DS__
#include <3ds.h>
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.inl"
#undef STB_VORBIS_HEADER_ONLY
#endif

#define AUDIO_NAME 64
#define SE_VOICES 4
#define STREAM_BUFS 3
#define STREAM_FRAMES 2048

typedef struct {
    AudioSpec spec;
    bool active;
    bool loop;
    bool paused;
    int fadeLeft, fadeTotal;
    int fadeFrom, fadeTo;
    int curVol;                 // faded volume 0..100
    uint32_t pos;               // sample frames, for ME resume
} Voice;

static char s_root[128];
static bool s_ready;
static Voice s_bgm, s_bgs, s_me;
static Voice s_se[SE_VOICES];
static AudioSpec s_savedBgm;
static bool s_savedValid;
static AudioSpec s_battleBgm, s_victoryMe, s_defeatMe, s_titleBgm, s_gameoverMe;
static AudioSpec s_mapBgm, s_mapBgs;
static bool s_mapAutoBgm, s_mapAutoBgs;
static AudioSpec s_sysSe[24];
static AudioSpec s_savedBattleBgm, s_savedBattleBgs;
static bool s_inBattle;
static int s_sePlays;
static bool s_bgmPausedByMe;
static bool s_holdLoadedAudio;

static void specClear(AudioSpec *s) {
    memset(s, 0, sizeof(*s));
    s->volume = 90;
    s->pitch = 100;
}

static void specCopy(AudioSpec *d, const AudioSpec *s) {
    if (!s) { specClear(d); return; }
    *d = *s;
    d->name[AUDIO_NAME - 1] = '\0';
    if (d->volume < 0) d->volume = 0;
    if (d->volume > 100) d->volume = 100;
    if (d->pitch < 50) d->pitch = 50;
    if (d->pitch > 150) d->pitch = 150;
    if (d->pan < -100) d->pan = -100;
    if (d->pan > 100) d->pan = 100;
}

static bool specSame(const AudioSpec *a, const AudioSpec *b) {
    return a && b && a->name[0] && strcmp(a->name, b->name) == 0;
}

static void voiceStop(Voice *v) {
    v->active = false;
    v->paused = false;
    v->fadeLeft = v->fadeTotal = 0;
    v->curVol = 0;
    v->pos = 0;
}

static void voiceStart(Voice *v, const AudioSpec *s, bool loop) {
    specCopy(&v->spec, s);
    v->active = v->spec.name[0] != '\0';
    v->loop = loop;
    v->paused = false;
    v->fadeLeft = v->fadeTotal = 0;
    v->curVol = v->spec.volume;
    v->pos = 0;
}

static void voiceFade(Voice *v, int seconds) {
    if (!v->active) return;
    if (seconds <= 0) { voiceStop(v); return; }
    v->fadeTotal = v->fadeLeft = seconds * 60;
    v->fadeFrom = v->curVol;
    v->fadeTo = 0;
}

static void voiceTick(Voice *v) {
    if (!v->active || v->paused) return;
    if (v->fadeLeft > 0) {
        v->fadeLeft--;
        int done = v->fadeTotal - v->fadeLeft;
        v->curVol = v->fadeFrom + (v->fadeTo - v->fadeFrom) * done / (v->fadeTotal ? v->fadeTotal : 1);
        if (v->fadeLeft == 0) voiceStop(v);
    }
}

// ---------------------------------------------------------------------------
// File lookup: audio/<kind>/<name>.wav then .ogg. Missing files stay silent.
// ---------------------------------------------------------------------------

static void sanitize(const char *in, char *out, size_t n) {
    size_t i = 0;
    for (; in && *in && i + 1 < n; in++) {
        char c = *in;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '_' || c == ' ' || c == '.';
        out[i++] = ok ? c : '_';
    }
    out[i] = '\0';
}

static bool findAudio(const char *kind, const char *name, char *path, size_t n, const char **ext) {
    char safe[AUDIO_NAME];
    sanitize(name, safe, sizeof(safe));
    if (!safe[0] || !s_root[0]) return false;
    const char *exts[] = { "wav", "ogg" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, n, "%saudio/%s/%s.%s", s_root, kind, safe, exts[i]);
        FILE *f = fopen(path, "rb");
        if (f) { fclose(f); if (ext) *ext = exts[i]; return true; }
    }
    return false;
}

static void parseSpecLine(const char *line, AudioSpec *out) {
    specClear(out);
    char name[AUDIO_NAME];
    int vol = 90, pitch = 100, pan = 0;
    if (sscanf(line, "%63s %d %d %d", name, &vol, &pitch, &pan) >= 1) {
        if (strcmp(name, "-") != 0) snprintf(out->name, sizeof(out->name), "%s", name);
        out->volume = vol; out->pitch = pitch; out->pan = pan;
    }
}

static void loadSystem(void) {
    char path[192];
    snprintf(path, sizeof(path), "%saudio/system.txt", s_root);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[160], key[32];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%31s", key) != 1) continue;
        const char *rest = line + strlen(key);
        while (*rest == ' ' || *rest == '\t') rest++;
        if (!strcmp(key, "titleBgm")) parseSpecLine(rest, &s_titleBgm);
        else if (!strcmp(key, "battleBgm")) parseSpecLine(rest, &s_battleBgm);
        else if (!strcmp(key, "victoryMe")) parseSpecLine(rest, &s_victoryMe);
        else if (!strcmp(key, "defeatMe")) parseSpecLine(rest, &s_defeatMe);
        else if (!strcmp(key, "gameoverMe")) parseSpecLine(rest, &s_gameoverMe);
        else if (!strcmp(key, "se")) {
            int idx = -1;
            char spec[128];
            if (sscanf(rest, "%d %127[^\n]", &idx, spec) >= 1 && idx >= 0 && idx < 24)
                parseSpecLine(spec, &s_sysSe[idx]);
        }
    }
    fclose(f);
}

// ---------------------------------------------------------------------------
// 3DS backend: ndsp streams. Host builds keep the MV state only.
// ---------------------------------------------------------------------------

#ifdef __3DS__

typedef struct {
    bool used;
    bool loop;
    bool ogg;
    FILE *fp;
    stb_vorbis *vorb;
    int channels, rate;
    uint32_t dataOff, dataBytes, dataPos;
    ndspWaveBuf buf[STREAM_BUFS];
    int16_t *pcm[STREAM_BUFS];
    int chan;
    Voice *voice;
} Stream;

static Stream s_stBgm, s_stBgs, s_stMe, s_stSe[SE_VOICES];
static bool s_ndsp;

static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool wavOpen(Stream *st, FILE *fp) {
    unsigned char hdr[12];
    if (fread(hdr, 1, 12, fp) != 12 || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4))
        return false;
    int channels = 0, rate = 0, bits = 0;
    uint32_t dataOff = 0, dataBytes = 0;
    for (;;) {
        unsigned char ch[8];
        if (fread(ch, 1, 8, fp) != 8) break;
        uint32_t sz = rd32(ch + 4);
        if (!memcmp(ch, "fmt ", 4)) {
            unsigned char fmt[16];
            if (sz < 16 || fread(fmt, 1, 16, fp) != 16) return false;
            if (rd16(fmt) != 1) return false;          // PCM only
            channels = rd16(fmt + 2);
            rate = (int)rd32(fmt + 4);
            bits = rd16(fmt + 14);
            if (sz > 16) fseek(fp, (long)(sz - 16), SEEK_CUR);
        } else if (!memcmp(ch, "data", 4)) {
            dataOff = (uint32_t)ftell(fp);
            dataBytes = sz;
            break;
        } else {
            fseek(fp, (long)sz, SEEK_CUR);
        }
        if (sz & 1) fseek(fp, 1, SEEK_CUR);
    }
    if (bits != 16 || channels < 1 || channels > 2 || rate <= 0 || !dataBytes) return false;
    st->fp = fp;
    st->ogg = false;
    st->channels = channels;
    st->rate = rate;
    st->dataOff = dataOff;
    st->dataBytes = dataBytes;
    st->dataPos = 0;
    fseek(fp, (long)dataOff, SEEK_SET);
    return true;
}

static void streamClose(Stream *st) {
    if (!st->used) return;
    ndspChnWaveBufClear(st->chan);
    if (st->vorb) { stb_vorbis_close(st->vorb); st->vorb = NULL; }
    if (st->fp) { fclose(st->fp); st->fp = NULL; }
    for (int i = 0; i < STREAM_BUFS; i++) {
        if (st->pcm[i]) { linearFree(st->pcm[i]); st->pcm[i] = NULL; }
    }
    st->used = false;
    st->voice = NULL;
}

static bool streamOpen(Stream *st, int chan, const char *kind, Voice *voice) {
    streamClose(st);
    char path[192];
    const char *ext = NULL;
    if (!findAudio(kind, voice->spec.name, path, sizeof(path), &ext)) return false;
    st->chan = chan;
    st->voice = voice;
    st->loop = voice->loop;
    if (!strcmp(ext, "ogg")) {
        int err = 0;
        st->vorb = stb_vorbis_open_filename(path, &err, NULL);
        if (!st->vorb) return false;
        stb_vorbis_info info = stb_vorbis_get_info(st->vorb);
        st->ogg = true;
        st->channels = info.channels;
        st->rate = (int)info.sample_rate;
        if (voice->pos) stb_vorbis_seek_frame(st->vorb, voice->pos);
    } else {
        FILE *fp = fopen(path, "rb");
        if (!fp || !wavOpen(st, fp)) { if (fp) fclose(fp); return false; }
        if (voice->pos && st->channels) {
            uint32_t bytes = voice->pos * (uint32_t)st->channels * 2;
            if (bytes < st->dataBytes) {
                st->dataPos = bytes;
                fseek(st->fp, (long)(st->dataOff + bytes), SEEK_SET);
            }
        }
    }
    for (int i = 0; i < STREAM_BUFS; i++) {
        st->pcm[i] = (int16_t *)linearAlloc(STREAM_FRAMES * 2 * sizeof(int16_t));
        if (!st->pcm[i]) { streamClose(st); return false; }
        memset(&st->buf[i], 0, sizeof(st->buf[i]));
    }
    ndspChnReset(chan);
    ndspChnSetInterp(chan, NDSP_INTERP_LINEAR);
    ndspChnSetFormat(chan, NDSP_FORMAT_STEREO_PCM16);
    float rate = (float)st->rate * (float)voice->spec.pitch / 100.0f;
    if (rate < 8000) rate = 8000;
    ndspChnSetRate(chan, rate);
    st->used = true;
    return true;
}

static int streamRead(Stream *st, int16_t *dst, int frames) {
    int got = 0;
    if (st->ogg) {
        // stb_vorbis writes interleaved shorts; upmix mono to stereo.
        if (st->channels == 1) {
            int16_t tmp[STREAM_FRAMES];
            got = stb_vorbis_get_samples_short_interleaved(st->vorb, 1, tmp, frames);
            for (int i = 0; i < got; i++) { dst[i * 2] = tmp[i]; dst[i * 2 + 1] = tmp[i]; }
        } else {
            got = stb_vorbis_get_samples_short_interleaved(st->vorb, 2, dst, frames * 2);
        }
        if (got <= 0 && st->loop) {
            stb_vorbis_seek_start(st->vorb);
            if (st->channels == 1) {
                int16_t tmp[STREAM_FRAMES];
                got = stb_vorbis_get_samples_short_interleaved(st->vorb, 1, tmp, frames);
                for (int i = 0; i < got; i++) { dst[i * 2] = tmp[i]; dst[i * 2 + 1] = tmp[i]; }
            } else {
                got = stb_vorbis_get_samples_short_interleaved(st->vorb, 2, dst, frames * 2);
            }
        }
    } else if (st->fp) {
        int ch = st->channels;
        int16_t tmp[STREAM_FRAMES * 2];
        uint32_t want = (uint32_t)frames * (uint32_t)ch * 2;
        uint32_t left = st->dataBytes - st->dataPos;
        if (want > left) want = left;
        size_t n = want ? fread(tmp, 1, want, st->fp) : 0;
        st->dataPos += (uint32_t)n;
        got = (int)(n / (size_t)(ch * 2));
        for (int i = 0; i < got; i++) {
            if (ch == 1) { dst[i * 2] = tmp[i]; dst[i * 2 + 1] = tmp[i]; }
            else { dst[i * 2] = tmp[i * 2]; dst[i * 2 + 1] = tmp[i * 2 + 1]; }
        }
        if (got <= 0 && st->loop) {
            st->dataPos = 0;
            fseek(st->fp, (long)st->dataOff, SEEK_SET);
            return streamRead(st, dst, frames);
        }
    }
    if (st->voice) st->voice->pos += (uint32_t)(got > 0 ? got : 0);
    return got;
}

static void streamApplyMix(Stream *st) {
    if (!st->used || !st->voice) return;
    float vol = (float)st->voice->curVol / 100.0f;
    float pan = (float)st->voice->spec.pan / 100.0f;
    float left = vol * (pan > 0 ? 1.0f - pan : 1.0f);
    float right = vol * (pan < 0 ? 1.0f + pan : 1.0f);
    float mix[12];
    memset(mix, 0, sizeof(mix));
    mix[0] = left;
    mix[1] = right;
    ndspChnSetMix(st->chan, mix);
}

static void streamPump(Stream *st) {
    if (!st->used || !st->voice || st->voice->paused) return;
    streamApplyMix(st);
    for (int i = 0; i < STREAM_BUFS; i++) {
        if (st->buf[i].status == NDSP_WBUF_QUEUED || st->buf[i].status == NDSP_WBUF_PLAYING)
            continue;
        int got = streamRead(st, st->pcm[i], STREAM_FRAMES);
        if (got <= 0) {
            if (!st->loop) {
                bool any = false;
                for (int k = 0; k < STREAM_BUFS; k++)
                    if (st->buf[k].status == NDSP_WBUF_QUEUED || st->buf[k].status == NDSP_WBUF_PLAYING)
                        any = true;
                if (!any) {
                    voiceStop(st->voice);
                    streamClose(st);
                }
            }
            return;
        }
        memset(&st->buf[i], 0, sizeof(st->buf[i]));
        st->buf[i].data_vaddr = st->pcm[i];
        st->buf[i].nsamples = (u32)got;
        DSP_FlushDataCache(st->pcm[i], (u32)got * 4);
        ndspChnWaveBufAdd(st->chan, &st->buf[i]);
    }
}

static void backendStart(Stream *st, int chan, const char *kind, Voice *voice) {
    if (!s_ndsp || !voice->active) { streamClose(st); return; }
    if (!streamOpen(st, chan, kind, voice)) {
        // File missing: keep MV state, play silence.
        streamClose(st);
    }
}

static void backendStop(Stream *st) { streamClose(st); }

static void backendInit(void) {
    s_ndsp = false;
    if (R_FAILED(ndspInit())) return;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspSetOutputCount(1);
    s_ndsp = true;
}

static void backendExit(void) {
    streamClose(&s_stBgm);
    streamClose(&s_stBgs);
    streamClose(&s_stMe);
    for (int i = 0; i < SE_VOICES; i++) streamClose(&s_stSe[i]);
    if (s_ndsp) ndspExit();
    s_ndsp = false;
}

static void backendUpdate(void) {
    if (!s_ndsp) return;
    streamPump(&s_stBgm);
    streamPump(&s_stBgs);
    streamPump(&s_stMe);
    for (int i = 0; i < SE_VOICES; i++) streamPump(&s_stSe[i]);
}

static void backendPlayBgm(void) { backendStart(&s_stBgm, 0, "bgm", &s_bgm); }
static void backendPlayBgs(void) { backendStart(&s_stBgs, 1, "bgs", &s_bgs); }
static void backendPlayMe(void) { backendStart(&s_stMe, 2, "me", &s_me); }
static void backendPlaySe(int slot) { backendStart(&s_stSe[slot], 3 + slot, "se", &s_se[slot]); }
static void backendStopBgm(void) { backendStop(&s_stBgm); }
static void backendStopBgs(void) { backendStop(&s_stBgs); }
static void backendStopMe(void) { backendStop(&s_stMe); }
static void backendStopSe(void) { for (int i = 0; i < SE_VOICES; i++) backendStop(&s_stSe[i]); }
static void backendPauseBgm(void) {
    if (s_stBgm.used) ndspChnWaveBufClear(0);
}

#else

static void backendInit(void) {}
static void backendExit(void) {}
static void backendUpdate(void) {
    // Host: ME ends immediately so tests can observe resume without a DSP.
    if (s_me.active) {
        voiceStop(&s_me);
        if (s_bgmPausedByMe) {
            s_bgmPausedByMe = false;
            s_bgm.paused = false;
            s_bgm.active = s_bgm.spec.name[0] != '\0';
        }
    }
    for (int i = 0; i < SE_VOICES; i++)
        if (s_se[i].active) voiceStop(&s_se[i]);
}
static void backendPlayBgm(void) { (void)findAudio; }
static void backendPlayBgs(void) {}
static void backendPlayMe(void) {}
static void backendPlaySe(int slot) { (void)slot; }
static void backendStopBgm(void) {}
static void backendStopBgs(void) {}
static void backendStopMe(void) {}
static void backendStopSe(void) {}
static void backendPauseBgm(void) {}

#endif

// ---------------------------------------------------------------------------
// Public MV-facing API
// ---------------------------------------------------------------------------

void audioInit(const char *root) {
    memset(&s_bgm, 0, sizeof(s_bgm));
    memset(&s_bgs, 0, sizeof(s_bgs));
    memset(&s_me, 0, sizeof(s_me));
    memset(s_se, 0, sizeof(s_se));
    specClear(&s_savedBgm);
    specClear(&s_battleBgm);
    specClear(&s_victoryMe);
    specClear(&s_defeatMe);
    specClear(&s_titleBgm);
    specClear(&s_gameoverMe);
    specClear(&s_mapBgm);
    specClear(&s_mapBgs);
    for (int i = 0; i < 24; i++) specClear(&s_sysSe[i]);
    s_savedValid = false;
    s_inBattle = false;
    s_sePlays = 0;
    s_bgmPausedByMe = false;
    s_mapAutoBgm = s_mapAutoBgs = false;
    snprintf(s_root, sizeof(s_root), "%s", root ? root : "");
    loadSystem();
    backendInit();
#ifdef __3DS__
    s_ready = s_ndsp;
#else
    s_ready = false;
#endif
}

void audioExit(void) {
    backendExit();
    s_ready = false;
}

bool audioReady(void) { return s_ready; }

void audioPlayBgm(const AudioSpec *s) {
    if (!s || !s->name[0]) {
        voiceStop(&s_bgm);
        backendStopBgm();
        return;
    }
    if (s_bgm.active && specSame(&s_bgm.spec, s) && !s_bgmPausedByMe) {
        specCopy(&s_bgm.spec, s);
        s_bgm.curVol = s_bgm.spec.volume;
        s_bgm.fadeLeft = 0;
        return;
    }
    voiceStart(&s_bgm, s, true);
    s_bgmPausedByMe = false;
    backendPlayBgm();
}

void audioFadeBgm(int seconds) {
    voiceFade(&s_bgm, seconds);
    if (!s_bgm.active) backendStopBgm();
}

void audioSaveBgm(void) {
    specCopy(&s_savedBgm, &s_bgm.spec);
    s_savedValid = s_bgm.spec.name[0] != '\0';
}

void audioReplayBgm(void) {
    if (s_savedValid) audioPlayBgm(&s_savedBgm);
}

void audioPlayBgs(const AudioSpec *s) {
    if (!s || !s->name[0]) {
        voiceStop(&s_bgs);
        backendStopBgs();
        return;
    }
    if (s_bgs.active && specSame(&s_bgs.spec, s)) {
        specCopy(&s_bgs.spec, s);
        s_bgs.curVol = s_bgs.spec.volume;
        s_bgs.fadeLeft = 0;
        return;
    }
    voiceStart(&s_bgs, s, true);
    backendPlayBgs();
}

void audioFadeBgs(int seconds) {
    voiceFade(&s_bgs, seconds);
    if (!s_bgs.active) backendStopBgs();
}

void audioPlayMe(const AudioSpec *s) {
    if (!s || !s->name[0]) return;
    if (s_bgm.active) {
        s_bgm.paused = true;
        s_bgmPausedByMe = true;
        backendPauseBgm();
    }
    voiceStart(&s_me, s, false);
    backendPlayMe();
}

void audioPlaySe(const AudioSpec *s) {
    if (!s || !s->name[0]) return;
    int slot = 0;
    for (int i = 0; i < SE_VOICES; i++) if (!s_se[i].active) { slot = i; break; }
    voiceStart(&s_se[slot], s, false);
    s_sePlays++;
    backendPlaySe(slot);
}

void audioStopSe(void) {
    for (int i = 0; i < SE_VOICES; i++) voiceStop(&s_se[i]);
    backendStopSe();
}

void audioPlaySystemSe(int soundIndex) {
    if (soundIndex < 0 || soundIndex >= 24) return;
    audioPlaySe(&s_sysSe[soundIndex]);
}

void audioOnTitle(void) {
    audioStopSe();
    voiceStop(&s_bgs);
    backendStopBgs();
    s_inBattle = false;
    if (s_titleBgm.name[0]) audioPlayBgm(&s_titleBgm);
}

void audioOnMap(const char *mapDir) {
    specClear(&s_mapBgm);
    specClear(&s_mapBgs);
    s_mapAutoBgm = s_mapAutoBgs = false;
    if (mapDir) {
        char path[192];
        snprintf(path, sizeof(path), "%saudio.txt", mapDir);
        FILE *f = fopen(path, "r");
        if (!f) {
            const char *tag = strstr(mapDir, "Map");
            int mapId = tag ? atoi(tag + 3) : 0;
            if (mapId > 0) {
                snprintf(path, sizeof(path), "%saudio/maps/Map%03d.txt", s_root, mapId);
                f = fopen(path, "r");
            }
        }
        if (f) {
            char line[160], key[16], name[AUDIO_NAME];
            int vol = 90, pitch = 100, pan = 0, autoplay = 0;
            while (fgets(line, sizeof(line), f)) {
                if (sscanf(line, "%15s %63s %d %d %d %d", key, name, &vol, &pitch, &pan, &autoplay) < 2)
                    continue;
                AudioSpec *dst = !strcmp(key, "bgs") ? &s_mapBgs : &s_mapBgm;
                specClear(dst);
                if (strcmp(name, "-") != 0) snprintf(dst->name, sizeof(dst->name), "%s", name);
                dst->volume = vol; dst->pitch = pitch; dst->pan = pan;
                if (!strcmp(key, "bgs")) s_mapAutoBgs = autoplay != 0;
                else s_mapAutoBgm = autoplay != 0;
            }
            fclose(f);
        }
    }
    if (s_inBattle) return;
    if (s_holdLoadedAudio) {          // save load restores BGM/BGS after the map
        s_holdLoadedAudio = false;
        return;
    }
    if (s_mapAutoBgm) audioPlayBgm(&s_mapBgm);
    if (s_mapAutoBgs) audioPlayBgs(&s_mapBgs);
}

void audioOnBattleStart(void) {
    specCopy(&s_savedBattleBgm, &s_bgm.spec);
    specCopy(&s_savedBattleBgs, &s_bgs.spec);
    s_inBattle = true;
    voiceStop(&s_bgs);
    backendStopBgs();
    audioPlaySystemSe(SE_BATTLE_START);
    if (s_battleBgm.name[0]) audioPlayBgm(&s_battleBgm);
}

void audioOnVictory(void) {
    if (s_victoryMe.name[0]) audioPlayMe(&s_victoryMe);
}

void audioOnDefeat(void) {
    if (s_defeatMe.name[0]) audioPlayMe(&s_defeatMe);
}

void audioOnBattleEnd(int result) {
    (void)result;
    s_inBattle = false;
    if (s_savedBattleBgm.name[0]) audioPlayBgm(&s_savedBattleBgm);
    else { voiceStop(&s_bgm); backendStopBgm(); }
    if (s_savedBattleBgs.name[0]) audioPlayBgs(&s_savedBattleBgs);
}

void audioOnGameOver(void) {
    audioStopSe();
    voiceStop(&s_bgs);
    backendStopBgs();
    if (s_gameoverMe.name[0]) audioPlayMe(&s_gameoverMe);
    else { voiceStop(&s_bgm); backendStopBgm(); }
}

void audioStopAll(void) {
    voiceStop(&s_bgm); voiceStop(&s_bgs); voiceStop(&s_me);
    audioStopSe();
    backendStopBgm(); backendStopBgs(); backendStopMe();
    s_bgmPausedByMe = false;
    s_inBattle = false;
}

void audioSetBattleBgm(const AudioSpec *s) { specCopy(&s_battleBgm, s); }
void audioSetVictoryMe(const AudioSpec *s) { specCopy(&s_victoryMe, s); }
void audioSetDefeatMe(const AudioSpec *s) { specCopy(&s_defeatMe, s); }

const AudioSpec *audioCurrentBgm(void) { return &s_bgm.spec; }
const AudioSpec *audioCurrentBgs(void) { return &s_bgs.spec; }
const AudioSpec *audioSavedBgm(void) { return &s_savedBgm; }
bool audioMePlaying(void) { return s_me.active; }
bool audioBgmPausedByMe(void) { return s_bgmPausedByMe; }
int audioBgmFadeFrames(void) { return s_bgm.fadeLeft; }
int audioLastSeCount(void) { return s_sePlays; }

void audioUpdate(void) {
    voiceTick(&s_bgm);
    voiceTick(&s_bgs);
    if (!s_bgm.active) backendStopBgm();
    if (!s_bgs.active) backendStopBgs();
#ifdef __3DS__
    bool meWas = s_me.active;
#endif
    backendUpdate();
#ifdef __3DS__
    if (meWas && !s_me.active && s_bgmPausedByMe) {
        s_bgmPausedByMe = false;
        s_bgm.paused = false;
        if (s_bgm.spec.name[0]) backendPlayBgm();
    }
#endif
}

static void wrSpec(FILE *f, const AudioSpec *s) {
    fwrite(s->name, 1, AUDIO_NAME, f);
    int32_t v[3] = { s->volume, s->pitch, s->pan };
    fwrite(v, 4, 3, f);
}

static bool rdSpec(FILE *f, AudioSpec *s) {
    if (fread(s->name, 1, AUDIO_NAME, f) != AUDIO_NAME) return false;
    s->name[AUDIO_NAME - 1] = '\0';
    int32_t v[3];
    if (fread(v, 4, 3, f) != 3) return false;
    s->volume = v[0]; s->pitch = v[1]; s->pan = v[2];
    return true;
}

void audioSaveWrite(void *fp) {
    FILE *f = (FILE *)fp;
    wrSpec(f, &s_bgm.spec);
    wrSpec(f, &s_bgs.spec);
    wrSpec(f, &s_savedBgm);
    wrSpec(f, &s_battleBgm);
    wrSpec(f, &s_victoryMe);
    wrSpec(f, &s_defeatMe);
    uint8_t flags = (uint8_t)((s_savedValid ? 1 : 0) | (s_bgm.active ? 2 : 0) | (s_bgs.active ? 4 : 0));
    fwrite(&flags, 1, 1, f);
}

bool audioSaveRead(void *fp, uint16_t version) {
    if (version < 3) return true;
    FILE *f = (FILE *)fp;
    AudioSpec bgm, bgs, saved, battle, vic, def;
    if (!rdSpec(f, &bgm) || !rdSpec(f, &bgs) || !rdSpec(f, &saved)) return false;
    if (!rdSpec(f, &battle) || !rdSpec(f, &vic) || !rdSpec(f, &def)) return false;
    uint8_t flags = 0;
    if (fread(&flags, 1, 1, f) != 1) return false;
    specCopy(&s_savedBgm, &saved);
    specCopy(&s_battleBgm, &battle);
    specCopy(&s_victoryMe, &vic);
    specCopy(&s_defeatMe, &def);
    s_savedValid = flags & 1;
    s_holdLoadedAudio = true;
    if (flags & 2) audioPlayBgm(&bgm);
    else { voiceStop(&s_bgm); backendStopBgm(); specCopy(&s_bgm.spec, &bgm); }
    if (flags & 4) audioPlayBgs(&bgs);
    else { voiceStop(&s_bgs); backendStopBgs(); specCopy(&s_bgs.spec, &bgs); }
    return true;
}
