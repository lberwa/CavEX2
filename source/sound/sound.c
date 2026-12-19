/*
	Copyright (c) 2022 ByteBit/xtreme8000

	This file is part of CavEX2.

	CavEX2 is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX2 is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX2.  If not, see <http://www.gnu.org/licenses/>.
*/


#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound.h"
#include "config.h"
#include "game/game_state.h"

/* ======================================================================
 * Shared by all platforms: sound file names and positional volume
 * ====================================================================== */

#define PCM_COUNT ((int)(pcm_orb) + 1)

/* Wii and DS play raw 16 bit little-endian stereo PCM at 44.1 kHz, the PC
 * decodes WAV files. The file names are the same. */
#ifdef PLATFORM_PC
#define SOUND_PCM_EXT "wav"
#else
#define SOUND_PCM_EXT "pcm"
#endif

/* File name of every effect, relative to paths.sounds, without extension. */
static const char* const pcm_names[PCM_COUNT] = {
	[pcm_click]            = "random/click",
	[pcm_chest_close]      = "random/chestclosed",
	[pcm_chest_open]       = "random/chestopen",
	[pcm_door_close]       = "random/door_close",
	[pcm_door_open]        = "random/door_open",
	[pcm_drink]            = "random/drink",
	[pcm_eat1]             = "random/eat1",
	[pcm_eat2]             = "random/eat2",
	[pcm_eat3]             = "random/eat3",
	[pcm_fuse]             = "random/fuse",
	[pcm_enderman_portal]  = "mob/endermen/portal",
	[pcm_sheep_say2]       = "mob/sheep/say2",
	[pcm_villager_idle2]   = "mob/villager/idle2",
	[pcm_zombie_say3]      = "mob/zombie/say3",
	[pcm_dig_sand1]        = "dig/sand1",
	[pcm_dig_stone3]       = "dig/stone3",
	[pcm_dig_wood2]        = "dig/wood2",
	[pcm_mob_hit2]         = "damage/hit2",
	[pcm_cave1]            = "ambient/cave/cave1",
	[pcm_piston_out]       = "tile/piston/out",
	[pcm_piston_in]        = "tile/piston/in",
	[pcm_note_harp]        = "note/harp",
	[pcm_note_pling]       = "note/pling",
	[pcm_note_bass]        = "note/bass",
	[pcm_mob_hit1]         = "damage/hit1",
	[pcm_mob_hit3]         = "damage/hit3",
	[pcm_fall_big]         = "damage/fallbig",
	[pcm_fall_small]       = "damage/fallsmall",
	[pcm_dig_grass1]       = "dig/grass1",
	[pcm_dig_grass2]       = "dig/grass2",
	[pcm_dig_grass3]       = "dig/grass3",
	[pcm_dig_grass4]       = "dig/grass4",
	[pcm_dig_cloth1]       = "dig/cloth1",
	[pcm_dig_cloth2]       = "dig/cloth2",
	[pcm_dig_cloth3]       = "dig/cloth3",
	[pcm_dig_cloth4]       = "dig/cloth4",
	[pcm_dig_gravel1]      = "dig/gravel1",
	[pcm_dig_gravel2]      = "dig/gravel2",
	[pcm_dig_gravel3]      = "dig/gravel3",
	[pcm_dig_gravel4]      = "dig/gravel4",
	[pcm_dig_wood1]        = "dig/wood1",
	[pcm_dig_wood3]        = "dig/wood3",
	[pcm_dig_wood4]        = "dig/wood4",
	[pcm_dig_stone1]       = "dig/stone1",
	[pcm_dig_stone2]       = "dig/stone2",
	[pcm_dig_stone4]       = "dig/stone4",
	[pcm_step_grass1]      = "step/grass1",
	[pcm_step_grass2]      = "step/grass2",
	[pcm_step_grass3]      = "step/grass3",
	[pcm_step_grass4]      = "step/grass4",
	[pcm_step_cloth1]      = "step/cloth1",
	[pcm_step_cloth2]      = "step/cloth2",
	[pcm_step_cloth3]      = "step/cloth3",
	[pcm_step_cloth4]      = "step/cloth4",
	[pcm_step_gravel1]     = "step/gravel1",
	[pcm_step_gravel2]     = "step/gravel2",
	[pcm_step_gravel3]     = "step/gravel3",
	[pcm_step_gravel4]     = "step/gravel4",
	[pcm_step_sand1]       = "step/sand1",
	[pcm_step_sand2]       = "step/sand2",
	[pcm_step_sand3]       = "step/sand3",
	[pcm_step_sand4]       = "step/sand4",
	[pcm_step_stone1]      = "step/stone1",
	[pcm_step_stone2]      = "step/stone2",
	[pcm_step_stone3]      = "step/stone3",
	[pcm_step_stone4]      = "step/stone4",
	[pcm_step_snow1]       = "step/snow1",
	[pcm_step_snow2]       = "step/snow2",
	[pcm_step_snow3]       = "step/snow3",
	[pcm_step_snow4]       = "step/snow4",
	[pcm_step_wood1]       = "step/wood1",
	[pcm_step_wood2]       = "step/wood2",
	[pcm_step_wood3]       = "step/wood3",
	[pcm_step_wood4]       = "step/wood4",
	[pcm_fire]             = "fire/fire",
	[pcm_sheep_say1]       = "mob/sheep/say1",
	[pcm_sheep_say3]       = "mob/sheep/say3",
	[pcm_creeper_death]    = "mob/creeper/death",
	[pcm_portal]           = "portal/portal",
	[pcm_portal_trigger]   = "portal/trigger",
	[pcm_portal_travel]    = "portal/travel",
	[pcm_cave2]            = "ambient/cave/cave2",
	[pcm_cave3]            = "ambient/cave/cave3",
	[pcm_cave4]            = "ambient/cave/cave4",
	[pcm_cave5]            = "ambient/cave/cave5",
	[pcm_cave6]            = "ambient/cave/cave6",
	[pcm_cave7]            = "ambient/cave/cave7",
	[pcm_cave8]            = "ambient/cave/cave8",
	[pcm_cave9]            = "ambient/cave/cave9",
	[pcm_cave10]           = "ambient/cave/cave10",
	[pcm_cave11]           = "ambient/cave/cave11",
	[pcm_cave12]           = "ambient/cave/cave12",
	[pcm_cave13]           = "ambient/cave/cave13",
	[pcm_rain1]            = "ambient/weather/rain1",
	[pcm_rain2]            = "ambient/weather/rain2",
	[pcm_rain3]            = "ambient/weather/rain3",
	[pcm_rain4]            = "ambient/weather/rain4",
	[pcm_thunder1]         = "ambient/weather/thunder1",
	[pcm_thunder2]         = "ambient/weather/thunder2",
	[pcm_thunder3]         = "ambient/weather/thunder3",
	[pcm_splash]           = "liquid/splash",
	[pcm_splash2]          = "liquid/splash2",
	[pcm_water]            = "liquid/water",
	[pcm_explode1]         = "random/explode1",
	[pcm_explode2]         = "random/explode2",
	[pcm_explode3]         = "random/explode3",
	[pcm_explode4]         = "random/explode4",
	[pcm_bowhit1]          = "random/bowhit1",
	[pcm_bowhit2]          = "random/bowhit2",
	[pcm_bowhit3]          = "random/bowhit3",
	[pcm_bowhit4]          = "random/bowhit4",
	[pcm_pop]              = "random/pop",
	[pcm_levelup]          = "random/levelup",
	[pcm_glass1]           = "random/glass1",
	[pcm_glass2]           = "random/glass2",
	[pcm_glass3]           = "random/glass3",
	[pcm_successful_hit]   = "random/successful_hit",
	[pcm_classic_hurt]     = "random/classic_hurt",
	[pcm_wood_click]       = "random/wood_click",
	[pcm_fizz]             = "random/fizz",
	[pcm_orb]              = "random/orb",
};

static const char* sound_get_pcm_path(enum pcm_sound sound) {
	static char fullpath[256];

	if((unsigned)sound >= (unsigned)PCM_COUNT || !pcm_names[sound])
		return NULL;

	const char* base = config_read_string(&gstate.config_user, "paths.sounds",
										  "assets/sound/sound");
	if(!base)
		return NULL;

	snprintf(fullpath, sizeof(fullpath), "%s/%s." SOUND_PCM_EXT, base,
			 pcm_names[sound]);
	return fullpath;
}

#ifndef PLATFORM_DS /* no music on the DS */
/* mp3_bg1 -> bg/bg1.mp3, mp3_bg2 -> bg/bg2.mp3, ... */
static const char* sound_get_bg_mp3_path(enum mp3_sound sound) {
	static char fullpath[256];

	const char* base
		= config_read_string(&gstate.config_user, "paths.MP3", "assets/sound");
	if(!base)
		return NULL;

	snprintf(fullpath, sizeof(fullpath), "%s/bg/bg%d.mp3", base,
			 (int)sound + 1);
	return fullpath;
}
#endif

#define SOUND_MAX_DIST 16.0f

/* Left/right volume (0..1) of a source at (sx, sy, sz) heard from cam. */
static void sound_calc_spatial(float sx, float sy, float sz, struct camera* cam,
							   float* out_L, float* out_R) {
	float dx = sx - cam->x;
	float dy = sy - cam->y;
	float dz = sz - cam->z;
	float dist = sqrtf(dx * dx + dy * dy + dz * dz);

	bool runtime_split = false;
#ifdef SPLITSCREEN
	runtime_split = splitscreen_enabled() && splitscreen_player_count() > 1;
#endif
	float vol;
	if(runtime_split)
		vol = 1.0f - dist / SOUND_MAX_DIST;
	else
		/* Keep a block-sized source at full volume when the player stands
		 * beside it, and fade linearly to silence at SOUND_MAX_DIST. */
		vol = 1.0f - fmaxf(0.0f, dist - 1.0f) / (SOUND_MAX_DIST - 1.0f);
	if(vol < 0.0f)
		vol = 0.0f;

	float pan = 0.0f;
	float hd = sqrtf(dx * dx + dz * dz);
	if(hd > 0.001f) {
		float rx = cosf(cam->rx);
		float rz = -sinf(cam->rx);
		pan = (dx * rx + dz * rz) / hd;
		if(pan > 1.0f)
			pan = 1.0f;
		if(pan < -1.0f)
			pan = -1.0f;
	}

	float fL = 1.0f - pan;
	if(fL > 1.0f) fL = 1.0f;
	if(fL < 0.0f) fL = 0.0f;
	float fR = 1.0f + pan;
	if(fR > 1.0f) fR = 1.0f;
	if(fR < 0.0f) fR = 0.0f;
	*out_L = vol * fL;
	*out_R = vol * fR;
}

/* Positional volume for all local players: the loudest player wins per ear. */
static void sound_spatial_lr(float wx, float wy, float wz, float* out_L,
							 float* out_R) {
	*out_L = 0.0f;
	*out_R = 0.0f;
#ifdef SPLITSCREEN
	if(splitscreen_enabled() && splitscreen_player_count() > 1) {
		int cnt = splitscreen_player_count();
		int actual = 0;
		for(int i = 0; i < cnt; i++) {
			if(!gstate.local_players[i])
				continue;
			struct camera* cam = (i == gstate.active_player) ?
				&gstate.camera :
				&gstate.cameras[i];
			float pL, pR;
			sound_calc_spatial(wx, wy, wz, cam, &pL, &pR);
			if(pL > *out_L) *out_L = pL;
			if(pR > *out_R) *out_R = pR;
			actual++;
		}
		if(actual == 0) {
			*out_L = 1.0f;
			*out_R = 1.0f;
		}
		return;
	}
#endif
	sound_calc_spatial(wx, wy, wz, &gstate.camera, out_L, out_R);
}

/* ======================================================================
 * Wii and DS: cached effects loaded by a worker thread. Only the voice
 * backend (snd_backend_*) and the file loader differ.
 * ====================================================================== */
#if defined(PLATFORM_WII) || defined(PLATFORM_DS)

#ifdef PLATFORM_WII
#include <ogc/audio.h>
#include <ogc/cache.h>
#include <asndlib.h>
#include <malloc.h>

#ifdef __XSI_VISIBLE
 #undef __XSI_VISIBLE
#endif
#ifdef __POSIX_VISIBLE 
 #undef __POSIX_VISIBLE
#endif

#define __XSI_VISIBLE 600
#define __POSIX_VISIBLE 200112
#include <unistd.h>
#include <time.h>

#include "network/server_comunication.h"
#include "sound/mp3/play_sound.h"
#endif

#ifdef PLATFORM_DS
#include <nds.h>
#endif

#include "platform/thread.h"

/* ---- SOUND DEBUG ---- Auf 1 setzen, neu kompilieren ---- */
#define SOUND_DEBUG 1
/* -------------------------------------------------------- */
#if SOUND_DEBUG && defined(PLATFORM_WII)
#include <stdarg.h>
static void _sdbg(const char* fmt, ...) {
    char buf[192];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    debug_send(buf);
}
#define SDBG(...) _sdbg(__VA_ARGS__)
#else
#define SDBG(...) ((void)0)
#endif

typedef struct {
    u8 *data;
    u32 size;
} wav_t;

// ── Sound-Cache ───────────────────────────────────────────────────────────────
#ifdef PLATFORM_DS
#define CACHE_MAX (256 * 1024) /* 4 MiB main RAM */
#else
#define CACHE_MAX (1400 * 1024)
#endif

typedef struct {
    u8  *data;
    u32  size;
    int  ref_count;
    u32  last_used;
    bool loading;
} snd_cache_t;

static snd_cache_t snd_cache[PCM_COUNT];
static u32         cache_used = 0;
static u32         frame_tick = 0;

#define MAX_VOICES 16
typedef struct {
    int voice;
    int sound_id;
    u8 *anon_data;
    u32 start_tick;
} voice_slot_t;

static voice_slot_t voices[MAX_VOICES];
static int          voices_n = 0;

typedef struct {
    bool  valid;
    bool  has_pos;
    float wx, wy, wz, vol_scale;
} pending_t;
static pending_t pending[PCM_COUNT];

typedef struct {
    int   sound_id;
    bool  has_pos;
    float wx, wy, wz, vol_scale;
} load_req_t;

typedef struct {
    int   sound_id;
    u8   *data;
    u32   size;
    bool  has_pos;
    float wx, wy, wz, vol_scale;
} load_res_t;

static struct thread         snd_loader_thread;
static struct thread_channel snd_req_chan;
static struct thread_channel snd_res_chan;

static float global_volume = 1.0f;
#ifdef PLATFORM_WII
static enum mp3_sound bg_playlist[16];
static int bg_playlist_num = 0;
#endif
static bool music_run = false;

/* ---- voice backend ---------------------------------------------------- */

static int snd_vol_clamp(float v, int max) {
    int i = (int)(v * (float)max);
    if(i < 0)   i = 0;
    if(i > max) i = max;
    return i;
}

#ifdef PLATFORM_WII
static wav_t load_file(const char *path) {
    wav_t w = {0};
    if(!path) return w;

    FILE *f = fopen(path, "rb");
    if(!f) {
        return w;
    }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    if(sz <= 0) { fclose(f); return w; }
    w.size = (size_t)sz;
    w.data = memalign(32, w.size);
    if(!w.data) { fclose(f); return w; }
    fread(w.data, 1, w.size, f);
    DCFlushRange(w.data, w.size);
    fclose(f);

    return w;
}

static void snd_backend_init(void) {
    soundhandler_init();
    ASND_Init();
    ASND_Pause(0);
    SND_Init(INIT_RATE_48000);
    SND_Pause(0);
}

/* SoundHandler streams the background music on ASND voice 0. The generic
 * first-free lookup does not know about that decoder and could reuse voice 0
 * for an effect, making the music quiet or stopping it. Keep voice 0
 * reserved even before music starts: music can be started while a short
 * effect is already playing. */
static int snd_backend_voice_play(u8 *data, u32 size, float vol_L,
                                  float vol_R) {
    int voice = SND_INVALID;
    for(int candidate = 1; candidate < MAX_SND_VOICES; candidate++) {
        if(ASND_StatusVoice(candidate) == SND_UNUSED) {
            voice = candidate;
            break;
        }
    }
    if(voice < 0)
        return -1;

    SND_SetVoice(voice, VOICE_STEREO_16BIT_LE, 44100, 0, data, size,
                 snd_vol_clamp(vol_L, 255), snd_vol_clamp(vol_R, 255), NULL);
    return voice;
}

static bool snd_backend_voice_active(int voice) {
    return ASND_StatusVoice(voice) != 0;
}

static void snd_backend_voice_stop(int voice) {
    ASND_StopVoice(voice);
}
#endif

#ifdef PLATFORM_DS
/* The .pcm files are stereo; DS channels are mono, so mix both channels
 * down while loading (halves the memory, too). */
static wav_t load_file(const char *path) {
    wav_t w = {0};
    if(!path) return w;

    FILE *f = fopen(path, "rb");
    if(!f)
        return w;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    if(sz < 4) { fclose(f); return w; }

    size_t frames = (size_t)sz / 4;
    int16_t *stereo = malloc(frames * 4);
    int16_t *mono = malloc(frames * 2);
    if(!stereo || !mono) {
        free(stereo);
        free(mono);
        fclose(f);
        return w;
    }
    frames = fread(stereo, 4, frames, f);
    fclose(f);

    for(size_t k = 0; k < frames; k++)
        mono[k] = (int16_t)(((int32_t)stereo[k * 2] + stereo[k * 2 + 1]) / 2);
    free(stereo);

    w.data = (u8 *)mono;
    w.size = frames * 2;
    /* the ARM7 reads the samples from main RAM */
    DC_FlushRange(w.data, w.size);
    return w;
}

static void snd_backend_init(void) {
    soundEnable();
    /* keep soundGetActiveChannels() cheap: no synchronous ARM7 round trip */
    soundSetAutoUpdate(true);
}

static int snd_backend_voice_play(u8 *data, u32 size, float vol_L,
                                  float vol_R) {
    float vol = fmaxf(vol_L, vol_R);
    int pan = 64;
    if(vol > 0.001f)
        pan = 64 + (int)((vol_R - vol_L) / vol * 63.0f);
    if(pan < 0)   pan = 0;
    if(pan > 127) pan = 127;

    int ch = soundPlaySample(data, SoundFormat_16Bit, size, 44100,
                             snd_vol_clamp(vol, 127), pan, false, 0);
    return ch >= 0 ? ch : -1;
}

static bool snd_backend_voice_active(int voice) {
    return (soundGetActiveChannels() & (1u << voice)) != 0;
}

static void snd_backend_voice_stop(int voice) {
    soundKill(voice);
}
#endif

// ── Loader-Thread ─────────────────────────────────────────────────────────────
static void* snd_loader_worker(void *arg) {
    (void)arg;
    for (;;) {
        load_req_t *req = NULL;
        tchannel_receive(&snd_req_chan, (void**)&req, true);
        if (!req) break;

        const char *path = sound_get_pcm_path((enum pcm_sound)req->sound_id);
        wav_t w = {0};
        if (path) w = load_file(path);

        load_res_t *res = malloc(sizeof(load_res_t));
        if (res) {
            res->sound_id  = req->sound_id;
            res->data      = w.data;
            res->size      = w.size;
            res->has_pos   = req->has_pos;
            res->wx        = req->wx;
            res->wy        = req->wy;
            res->wz        = req->wz;
            res->vol_scale = req->vol_scale;
            tchannel_send(&snd_res_chan, res, true);
        } else {
            if (w.data) free(w.data);
        }
        free(req);
    }
    return NULL;
}

static void cache_evict(u32 needed) {
    while (cache_used + needed > CACHE_MAX) {
        int oldest = -1;
        u32 oldest_tick = (u32)-1;
        for (int i = 0; i < PCM_COUNT; i++) {
            if (snd_cache[i].data && snd_cache[i].ref_count == 0
                && !snd_cache[i].loading
                && snd_cache[i].last_used < oldest_tick) {
                oldest = i;
                oldest_tick = snd_cache[i].last_used;
            }
        }
        if (oldest < 0) break;
        cache_used -= snd_cache[oldest].size;
        free(snd_cache[oldest].data);
        snd_cache[oldest].data = NULL;
        snd_cache[oldest].size = 0;
        SDBG("[SND] evict id=%d total=%lu", oldest, (unsigned long)cache_used);
    }
}

void sound_init() {
    memset(snd_cache, 0, sizeof(snd_cache));
    memset(pending,   0, sizeof(pending));
    voices_n   = 0;
    cache_used = 0;
    frame_tick = 0;

    tchannel_init(&snd_req_chan, 32);
    tchannel_init(&snd_res_chan, 32);
    thread_create(&snd_loader_thread, snd_loader_worker, NULL, 64);

    snd_backend_init();
}

/* ── Hintergrundmusik via SoundHandler (MP3-Streaming, nur Wii) ─────────── */
#ifdef PLATFORM_WII
#define BG_MUSIC
#define BG_VOICE 0   /* ASND-Voice-Slot für BG-Musik */

static bool bg_pending = false;  /* Decoder geladen, warte auf ersten Puffer */
static int  bg_vol     = 200;    /* Lautstärke 0-255 */

static bool st_sound_play_bg(enum mp3_sound sound) {
    const char *path = sound_get_bg_mp3_path(sound);
    if (!path) return false;
    soundhandler_stop(BG_VOICE);
    soundhandler_add_file(BG_VOICE, path);
    bg_pending = true;
    return true;
}
#endif

void sound_stop_bg() {
#ifdef BG_MUSIC
    soundhandler_stop(BG_VOICE);
    bg_pending = false;
#endif
    music_run  = false;
}

void sound_stop_effects(void) {
    for(int i = 0; i < voices_n; i++) {
        snd_backend_voice_stop(voices[i].voice);
        if(voices[i].sound_id >= 0 && voices[i].sound_id < PCM_COUNT)
            snd_cache[voices[i].sound_id].ref_count--;
        else if(voices[i].anon_data)
            free(voices[i].anon_data);
    }
    voices_n = 0;
    for(int i = 0; i < PCM_COUNT; i++)
        pending[i].valid = false;
}

void sound_resume_bg() {
#ifdef BG_MUSIC
    if (music_run) return;
    music_run      = true;
    bg_playlist_num = 0;
    st_sound_play_bg(bg_playlist[0]);
#endif
}
#ifdef BG_MUSIC
void sound_set_volume_bg(float volume) {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    global_volume = volume;
    bg_vol = (int)(volume * 255.0f);
}
#else
void sound_set_volume_bg(float volume) {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    global_volume = volume;
}
#endif


static void do_play(int sound_id, u8 *data, u32 size,
                        bool has_pos, float wx, float wy, float wz,
                        float vol_scale, bool anon);

void sound_update() {
    frame_tick++;

    // Fertig geladene Sounds vom Loader-Thread abholen
    load_res_t *res = NULL;
    while (tchannel_receive(&snd_res_chan, (void**)&res, false)) {
        int id = res->sound_id;
        snd_cache[id].loading = false;

        if (res->data) {
            cache_evict(res->size);
            if (cache_used + res->size <= CACHE_MAX) {
                snd_cache[id].data      = res->data;
                snd_cache[id].size      = res->size;
                snd_cache[id].ref_count = 0;
                snd_cache[id].last_used = frame_tick;
                cache_used += res->size;

                if (pending[id].valid && voices_n < MAX_VOICES)
                    do_play(id, res->data, res->size,
                                pending[id].has_pos,
                                pending[id].wx, pending[id].wy, pending[id].wz,
                                pending[id].vol_scale, false);
            } else {
                // Kein Platz im Cache → Sound einmalig ohne Caching abspielen
                if (pending[id].valid && voices_n < MAX_VOICES)
                    do_play(id, res->data, res->size,
                                pending[id].has_pos,
                                pending[id].wx, pending[id].wy, pending[id].wz,
                                pending[id].vol_scale, true);
                else
                    free(res->data);
            }
        }
        pending[id].valid = false;
        free(res);
    }

    // Fertig abgespielte Stimmen bereinigen und ref_count dekrementieren
    for (int i = 0; i < voices_n; ) {
        /* a voice that was just started may not report as active yet */
        if (frame_tick - voices[i].start_tick > 2
            && !snd_backend_voice_active(voices[i].voice)) {
            int sid = voices[i].sound_id;
            if (sid >= 0 && sid < PCM_COUNT)
                snd_cache[sid].ref_count--;
            else if (voices[i].anon_data)
                free(voices[i].anon_data);
            voices[i] = voices[--voices_n];
        } else {
            i++;
        }
    }

#ifdef BG_MUSIC
    if (music_run) {
        if (bg_pending) {
            /* Noch nicht fertig dekodiert — jeden Frame prüfen */
            if (soundhandler_play_if_ready(BG_VOICE, bg_vol, bg_vol))
                bg_pending = false;
        } else if (!soundhandler_is_playing(BG_VOICE)) {
            /* Track zu Ende — nächsten in der Playlist starten */
            bg_playlist_num++;
            if (bg_playlist_num >= 16)
                bg_playlist_num = 0;
            st_sound_play_bg(bg_playlist[bg_playlist_num]);
        }
    }
#endif
}


bool sound_play_bg(enum mp3_sound sound[16]) {
#ifdef BG_MUSIC
    if (!sound) return false;
    music_run = true;
    for (int i = 0; i < 16; i++)
        bg_playlist[i] = sound[i];
    return true;
#else
    return false;
#endif
}

// Interne Hilfsfunktion: Stimme starten (Puffer muss bereits im Speicher sein)
static void do_play(int sound_id, u8 *data, u32 size,
                    bool has_pos, float wx, float wy, float wz,
                    float vol_scale, bool anon) {
    if (voices_n >= MAX_VOICES) return;

    float vol_L, vol_R;
    float mv = gstate.settings.max_volume * (has_pos ? vol_scale : 1.0f);
    if (mv > 1.0f) mv = 1.0f;
    if (has_pos) {
        sound_spatial_lr(wx, wy, wz, &vol_L, &vol_R);
        vol_L *= mv; vol_R *= mv;
    } else {
        vol_L = mv; vol_R = mv;
    }

    int voice = snd_backend_voice_play(data, size, vol_L, vol_R);
    if(voice < 0)
        return;
    voices[voices_n].voice      = voice;
    voices[voices_n].sound_id   = anon ? -1 : sound_id;
    voices[voices_n].anon_data  = anon ? data : NULL;
    voices[voices_n].start_tick = frame_tick;
    voices_n++;

    if (!anon && sound_id >= 0 && sound_id < PCM_COUNT) {
        snd_cache[sound_id].ref_count++;
        snd_cache[sound_id].last_used = frame_tick;
    }

    SDBG("[SND] play id=%d anon=%d L=%d R=%d", sound_id, (int)anon,
         snd_vol_clamp(vol_L, 255), snd_vol_clamp(vol_R, 255));
}

bool sound_play(enum pcm_sound sound) {
    int id = (int)sound;
    if (id < 0 || id >= PCM_COUNT || voices_n >= MAX_VOICES) return false;

    if (snd_cache[id].data) {
        do_play(id, snd_cache[id].data, snd_cache[id].size,
                    false, 0, 0, 0, 1.0f, false);
        return true;
    }
    if (snd_cache[id].loading) {
        pending[id].valid     = true;
        pending[id].has_pos   = false;
        pending[id].vol_scale = 1.0f;
        return true;
    }
    load_req_t *req = malloc(sizeof(load_req_t));
    if (!req) return false;
    req->sound_id  = id;
    req->has_pos   = false;
    req->vol_scale = 1.0f;
    req->wx = req->wy = req->wz = 0.0f;
    snd_cache[id].loading = true;
    pending[id].valid     = true;
    pending[id].has_pos   = false;
    pending[id].vol_scale = 1.0f;
    if (!tchannel_send(&snd_req_chan, req, false)) {
        free(req);
        snd_cache[id].loading = false;
        pending[id].valid = false;
        return false;
    }
    return true;
}

bool sound_play_at_vol(enum pcm_sound sound, float wx, float wy, float wz,
                       float vol_scale) {
    int id = (int)sound;
    if (id < 0 || id >= PCM_COUNT || voices_n >= MAX_VOICES) return false;

    if (snd_cache[id].data) {
        do_play(id, snd_cache[id].data, snd_cache[id].size,
                    true, wx, wy, wz, vol_scale, false);
        return true;
    }
    if (snd_cache[id].loading) {
        pending[id].valid     = true;
        pending[id].has_pos   = true;
        pending[id].wx        = wx;
        pending[id].wy        = wy;
        pending[id].wz        = wz;
        pending[id].vol_scale = vol_scale;
        return true;
    }
    load_req_t *req = malloc(sizeof(load_req_t));
    if (!req) return false;
    req->sound_id  = id;
    req->has_pos   = true;
    req->wx = wx; req->wy = wy; req->wz = wz;
    req->vol_scale = vol_scale;
    snd_cache[id].loading = true;
    pending[id].valid     = true;
    pending[id].has_pos   = true;
    pending[id].wx        = wx;
    pending[id].wy        = wy;
    pending[id].wz        = wz;
    pending[id].vol_scale = vol_scale;
    if (!tchannel_send(&snd_req_chan, req, false)) {
        free(req);
        snd_cache[id].loading = false;
        pending[id].valid = false;
        return false;
    }
    return true;
}

bool sound_play_at_pitch(enum pcm_sound sound, float wx, float wy, float wz,
                         float vol_scale, float pitch) {
	(void)pitch;
	return sound_play_at_vol(sound, wx, wy, wz, vol_scale);
}

bool sound_play_at(enum pcm_sound sound, float wx, float wy, float wz) {
    return sound_play_at_vol(sound, wx, wy, wz, 1.0f);
}



#endif /* PLATFORM_WII || PLATFORM_DS */

/* ======================================================================
 * PC: PortAudio mixer
 * ====================================================================== */
#ifdef PLATFORM_PC
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#ifndef _WIN32
#include <unistd.h>
#include <fcntl.h>
#endif

#include "pc_sound/include/portaudio.h"
#include "sound.h"
#include "config.h"
#include "game/game_state.h"
#ifndef CAVEX_NO_MPG123
#include <mpg123.h>
#endif

#define MAX_PCM_PLAYLIST 16
#define OUT_CHANNELS 2      // Stream ist stereo (siehe Pa_OpenDefaultStream)

typedef struct {
    uint8_t *data;
    size_t size;
    size_t pos;
    float sample_pos;
    float step;
    int channels;
    int sample_rate;
    float vol_left;
    float vol_right;
} wav_t;

// PCM playlist
static wav_t pcm_playlist[MAX_PCM_PLAYLIST];
static int pcm_playlist_num = 0;

// Schuetzt pcm_playlist: der PortAudio-Callback laeuft in einem eigenen Thread,
// sound_play()/sound_update() im Main-Thread.
static pthread_mutex_t pcm_mutex = PTHREAD_MUTEX_INITIALIZER;

static float global_volume = 1.0f;

// PortAudio stream
static PaStream *pa_stream = NULL;

// Hintergrundmusik (PC)
static enum mp3_sound bg_playlist[16];
static int  bg_playlist_num = 0;
static bool music_run = false;
static wav_t bg_wav = {0};
static float bg_volume = 1.0f;
static pthread_mutex_t bg_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool bg_loader_active = false;

struct bg_loader_req {
    char path[256];
    float volume;
};

//----------------------
// WAV Loader
//----------------------
static wav_t load_wav_file(const char *path) {
    wav_t w = {0};

    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "Failed to open WAV file: %s\n", path);
        return w;
    }

    // RIFF/WAVE-Kopf pruefen
    unsigned char riff[12];
    if (fread(riff, 1, 12, f) != 12
        || memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        fprintf(stderr, "Not a RIFF/WAVE file: %s\n", path);
        fclose(f);
        return w;
    }

    int channels = 2, sample_rate = 44100, bits = 16;

    // Chunks der Reihe nach durchgehen und gezielt "fmt " und "data" lesen.
    // WICHTIG: es koennen andere Chunks (z.B. LIST/INFO) VOR "data" liegen --
    // deshalb NICHT einfach 44 Bytes ueberspringen.
    for (;;) {
        unsigned char ch[8];
        if (fread(ch, 1, 8, f) != 8)
            break;
        uint32_t csize = ch[4] | (ch[5] << 8) | (ch[6] << 16)
                         | ((uint32_t)ch[7] << 24);

        if (memcmp(ch, "fmt ", 4) == 0) {
            unsigned char fmt[16];
            uint32_t n = csize < 16 ? csize : 16;
            if (fread(fmt, 1, n, f) != n)
                break;
            channels = fmt[2] | (fmt[3] << 8);
            sample_rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16)
                          | ((uint32_t)fmt[7] << 24);
            bits = fmt[14] | (fmt[15] << 8);
            // Rest des fmt-Chunks + evtl. Pad-Byte ueberspringen
            if (csize > n)
                fseek(f, (long)(csize - n), SEEK_CUR);
            if (csize & 1)
                fseek(f, 1, SEEK_CUR);
        } else if (memcmp(ch, "data", 4) == 0) {
            w.data = malloc(csize);
            if (!w.data) {
                fclose(f);
                return w;
            }
            w.size = fread(w.data, 1, csize, f);
            break;
        } else {
            // unbekannter Chunk -> ueberspringen (+ Pad-Byte bei ungerader Groesse)
            fseek(f, (long)(csize + (csize & 1)), SEEK_CUR);
        }
    }
    fclose(f);

    w.pos = 0;
    w.sample_pos = 0.0f;
    w.step = 1.0f;
    w.channels = channels;
    w.sample_rate = sample_rate;

    // Der Callback erwartet 16-bit-PCM. Andere Formate lieber ablehnen als
    // Rauschen abspielen. (Das Konvertierungsskript erzeugt pcm_s16le/stereo/44100.)
    if (bits != 16 || !w.data) {
        if (bits != 16)
            fprintf(stderr, "WAV %s: erwartet 16-bit, ist %d-bit\n", path, bits);
        free(w.data);
        w.data = NULL;
        w.size = 0;
    }
    return w;
}

//----------------------
// Sound Pfade
//----------------------
static wav_t load_mp3_file(const char *path) {
    wav_t w = {0};
#ifdef CAVEX_NO_MPG123
    (void)path;
    return w;
#else
    if (!path) return w;

    mpg123_handle *mh = mpg123_new(NULL, NULL);
    if (!mh) return w;

    if (mpg123_open(mh, path) != MPG123_OK) {
        mpg123_delete(mh);
        return w;
    }

    long rate;
    int channels, encoding;
    if (mpg123_getformat(mh, &rate, &channels, &encoding) != MPG123_OK) {
        mpg123_close(mh);
        mpg123_delete(mh);
        return w;
    }

    // Immer als signed 16-bit ausgeben (passt zum PortAudio-Callback)
    mpg123_format_none(mh);
    mpg123_format(mh, rate, channels, MPG123_ENC_SIGNED_16);

    size_t buf_size = mpg123_outblock(mh);
    uint8_t *buf = malloc(buf_size);
    if (!buf) {
        mpg123_close(mh);
        mpg123_delete(mh);
        return w;
    }

    size_t capacity = buf_size * 16;
    uint8_t *pcm = malloc(capacity);
    if (!pcm) {
        free(buf);
        mpg123_close(mh);
        mpg123_delete(mh);
        return w;
    }
    size_t total = 0;

    size_t done;
    int err;
    while ((err = mpg123_read(mh, buf, buf_size, &done)) == MPG123_OK || done > 0) {
        if (total + done > capacity) {
            capacity = (total + done) * 2;
            uint8_t *tmp = realloc(pcm, capacity);
            if (!tmp) { free(pcm); pcm = NULL; break; }
            pcm = tmp;
        }
        memcpy(pcm + total, buf, done);
        total += done;
        if (err != MPG123_OK) break;
    }

    free(buf);
    mpg123_close(mh);
    mpg123_delete(mh);

    if (!pcm) return w;

    w.data        = pcm;
    w.size        = total;
    w.pos         = 0;
    w.channels    = channels;
    w.sample_rate = (int)rate;
    return w;
#endif
}

static void* bg_loader_thread_main(void* user) {
    struct bg_loader_req* req = user;
    wav_t new_bg = load_mp3_file(req->path);
    new_bg.vol_left  = req->volume;
    new_bg.vol_right = req->volume;

    pthread_mutex_lock(&bg_mutex);
    if(new_bg.data) {
        free(bg_wav.data);
        bg_wav = new_bg;
    } else {
        free(new_bg.data);
    }
    bg_loader_active = false;
    pthread_mutex_unlock(&bg_mutex);

    free(req);
    return NULL;
}

static void bg_load_async(const char* path, float volume) {
    if(!path)
        return;

    pthread_mutex_lock(&bg_mutex);
    if(bg_loader_active) {
        pthread_mutex_unlock(&bg_mutex);
        return;
    }
    bg_loader_active = true;
    pthread_mutex_unlock(&bg_mutex);

    struct bg_loader_req* req = malloc(sizeof(*req));
    if(!req) {
        pthread_mutex_lock(&bg_mutex);
        bg_loader_active = false;
        pthread_mutex_unlock(&bg_mutex);
        return;
    }
    snprintf(req->path, sizeof(req->path), "%s", path);
    req->volume = volume;

    pthread_t thread;
    if(pthread_create(&thread, NULL, bg_loader_thread_main, req) == 0) {
        pthread_detach(thread);
    } else {
        free(req);
        pthread_mutex_lock(&bg_mutex);
        bg_loader_active = false;
        pthread_mutex_unlock(&bg_mutex);
    }
}

//----------------------
// PortAudio Callback
//----------------------
static int pa_callback(const void *inputBuffer, void *outputBuffer,
                       unsigned long framesPerBuffer,
                       const PaStreamCallbackTimeInfo* timeInfo,
                       PaStreamCallbackFlags statusFlags,
                       void *userData) {
    float *out = (float*)outputBuffer;
    (void)inputBuffer;
    (void)timeInfo;
    (void)statusFlags;
    (void)userData;

    unsigned long total = framesPerBuffer * OUT_CHANNELS;

    // Immer zuerst mit Stille fuellen -- sonst spielt PortAudio bei leerer
    // Playlist den uninitialisierten Puffer ab (Dauerrauschen).
    for (unsigned long i = 0; i < total; i++)
        out[i] = 0.0f;

    pthread_mutex_lock(&pcm_mutex);
    for (int i = 0; i < pcm_playlist_num; i++) {
        wav_t *w = &pcm_playlist[i];
        if (!w->data || w->channels != OUT_CHANNELS)
            continue; // nur 16-bit-Stereo (siehe load_wav_file)

        const int16_t *data16 = (const int16_t*)w->data;
        size_t total_frames = w->size / (sizeof(int16_t) * OUT_CHANNELS);
        float step = w->step > 0.0f ? w->step : 1.0f;
        for (unsigned long frame = 0; frame < framesPerBuffer; frame++) {
            size_t source_frame = (size_t)w->sample_pos;
            if(source_frame >= total_frames)
                break;
            size_t source = source_frame * OUT_CHANNELS;
            size_t output = frame * OUT_CHANNELS;
            float left = out[output]
                + (data16[source] / 32768.0f) * w->vol_left;
            float right = out[output + 1]
                + (data16[source + 1] / 32768.0f) * w->vol_right;
            out[output] = left > 1.0f ? 1.0f : left < -1.0f ? -1.0f : left;
            out[output + 1] = right > 1.0f ? 1.0f : right < -1.0f ? -1.0f : right;
            w->sample_pos += step;
        }
        w->pos = (size_t)w->sample_pos * OUT_CHANNELS * sizeof(int16_t);
    }
    pthread_mutex_unlock(&pcm_mutex);

    pthread_mutex_lock(&bg_mutex);
    if (bg_wav.data && bg_wav.channels == OUT_CHANNELS) {
        const int16_t *data16 = (const int16_t*)bg_wav.data;
        size_t total_samples = bg_wav.size / sizeof(int16_t);
        size_t s = bg_wav.pos / sizeof(int16_t);
        for (unsigned long j = 0; j < total && s < total_samples; j++, s++) {
            float gain = (j % 2 == 0) ? bg_wav.vol_left : bg_wav.vol_right;
            float v = out[j] + (data16[s] / 32768.0f) * gain;
            if (v > 1.0f) v = 1.0f;
            else if (v < -1.0f) v = -1.0f;
            out[j] = v;
        }
        bg_wav.pos = s * sizeof(int16_t);
    }
    pthread_mutex_unlock(&bg_mutex);

    return paContinue;
}

//----------------------
// Init / Cleanup
//----------------------
void sound_init(void) {
    // Schon initialisiert? Sonst wuerde ein zweiter Stream auf demselben
    // Geraet geoeffnet -> zwei Callbacks, Chaos.
    if (pa_stream)
        return;

#ifndef CAVEX_NO_MPG123
    mpg123_init();
#endif

    // PortAudio/ALSA/JACK/BlueALSA schreiben beim Initialisieren jede Menge
    // Backend-Gemecker direkt nach stderr ("unable to open slave", "jack server
    // is not running", ...). Waehrend der Init stderr temporaer nach /dev/null
    // umleiten und danach wiederherstellen -> Konsole bleibt sauber.
#ifndef _WIN32
    int saved_stderr = dup(STDERR_FILENO);
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull != -1) {
        dup2(devnull, STDERR_FILENO);
        close(devnull);
    }
#endif

    PaError err = Pa_Initialize();
    if (err == paNoError) {
        err = Pa_OpenDefaultStream(&pa_stream,
                                   0,          // input channels
                                   2,          // output channels
                                   paFloat32,  // 32-bit float output
                                   44100,      // sample rate
                                   256,        // frames per buffer
                                   pa_callback,
                                   NULL);
        if (err == paNoError)
            Pa_StartStream(pa_stream);
    }

    // stderr wiederherstellen (VOR eventuellen Fehlermeldungen)
    #ifndef _WIN32
    if (saved_stderr != -1) {
        dup2(saved_stderr, STDERR_FILENO);
        close(saved_stderr);
    }
    #endif

    if (err != paNoError) {
        fprintf(stderr, "PortAudio init failed: %s\n", Pa_GetErrorText(err));
        pa_stream = NULL;
        return;
    }

    pcm_playlist_num = 0;
}

void sound_shutdown(void) {
    if (pa_stream) {
        Pa_StopStream(pa_stream);
        Pa_CloseStream(pa_stream);
        pa_stream = NULL;
    }
    Pa_Terminate();

    for (int i = 0; i < pcm_playlist_num; i++) {
        free(pcm_playlist[i].data);
    }
    pcm_playlist_num = 0;

    pthread_mutex_lock(&bg_mutex);
    free(bg_wav.data);
    bg_wav.data = NULL;
    pthread_mutex_unlock(&bg_mutex);

#ifndef CAVEX_NO_MPG123
    mpg123_exit();
#endif
}

//----------------------
// Volume
//----------------------
void sound_set_volume(float volume) {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    global_volume = volume;
}

//----------------------
// PCM Playback
//----------------------
bool sound_play(enum pcm_sound sound) {
    const char *path = sound_get_pcm_path(sound);
    if (!path) return false;

    wav_t w = load_wav_file(path);
    if (!w.data) return false;

    w.vol_left  = gstate.settings.max_volume;
    w.vol_right = gstate.settings.max_volume;

    pthread_mutex_lock(&pcm_mutex);
    if (pcm_playlist_num >= MAX_PCM_PLAYLIST) {
        pthread_mutex_unlock(&pcm_mutex);
        free(w.data);
        return false;
    }
    pcm_playlist[pcm_playlist_num++] = w;
    pthread_mutex_unlock(&pcm_mutex);
    return true;
}

bool sound_play_at_vol(enum pcm_sound sound, float wx, float wy, float wz,
                       float vol_scale) {
	return sound_play_at_pitch(sound, wx, wy, wz, vol_scale, 1.0f);
}

bool sound_play_at_pitch(enum pcm_sound sound, float wx, float wy, float wz,
                         float vol_scale, float pitch) {
    const char *path = sound_get_pcm_path(sound);
    if(!path) return false;

    wav_t w = load_wav_file(path);
    if(!w.data) return false;

    float vol_L, vol_R;
    sound_spatial_lr(wx, wy, wz, &vol_L, &vol_R);
    float mv = gstate.settings.max_volume * vol_scale;
    w.vol_left  = vol_L * mv;
    w.vol_right = vol_R * mv;
    if(sound == pcm_note_harp || sound == pcm_note_pling
       || sound == pcm_note_bass) {
        float dx = wx - gstate.camera.x;
        float dy = wy - gstate.camera.y;
        float dz = wz - gstate.camera.z;
#if 0
        printf("[NOTE_VOL] sound=%d dist=%.2f spatial_l=%.3f spatial_r=%.3f master=%.3f final_l=%.3f final_r=%.3f pitch=%.3f\n",
               (int)sound, sqrtf(dx * dx + dy * dy + dz * dz),
               vol_L, vol_R, gstate.settings.max_volume,
               w.vol_left, w.vol_right, pitch);
#endif
    }
    w.step = pitch > 0.05f ? pitch : 0.05f;
    w.sample_pos = 0.0f;

    pthread_mutex_lock(&pcm_mutex);
    if(pcm_playlist_num >= MAX_PCM_PLAYLIST) {
        pthread_mutex_unlock(&pcm_mutex);
        free(w.data);
        return false;
    }
    pcm_playlist[pcm_playlist_num++] = w;
    pthread_mutex_unlock(&pcm_mutex);
    return true;
}

bool sound_play_at(enum pcm_sound sound, float wx, float wy, float wz) {
    return sound_play_at_vol(sound, wx, wy, wz, 1.0f);
}

// Entfernt NUR fertig abgespielte PCM-Dateien (pos >= size). Vorher wurde hier
// jeden Frame ALLES freigegeben -> der Callback las freigegebenen Speicher
// (use-after-free) und kein Sound war je zu Ende hoerbar.
void sound_update(void) {
    if(pthread_mutex_trylock(&pcm_mutex) == 0) {
        int k = 0;
        for (int i = 0; i < pcm_playlist_num; i++) {
            wav_t *w = &pcm_playlist[i];
            if (w->data && w->pos < w->size) {
                pcm_playlist[k++] = *w;   // noch am Spielen -> behalten
            } else {
                free(w->data);            // fertig -> Speicher freigeben
            }
        }
        pcm_playlist_num = k;
        pthread_mutex_unlock(&pcm_mutex);
    }

    if (music_run) {
        bool bg_done = false;
        bool loader_active = false;
        if(pthread_mutex_trylock(&bg_mutex) == 0) {
            bg_done = !bg_wav.data || bg_wav.pos >= bg_wav.size;
            loader_active = bg_loader_active;
            pthread_mutex_unlock(&bg_mutex);
        }
        if (bg_done) {
            bg_playlist_num = (bg_playlist_num + 1) % 16;
            const char *path = sound_get_bg_mp3_path(bg_playlist[bg_playlist_num]);
            if (path && !loader_active)
                bg_load_async(path, bg_volume);
        }
    }
}

void sound_stop_bg(void) {
    music_run = false;
    pthread_mutex_lock(&bg_mutex);
    free(bg_wav.data);
    bg_wav.data = NULL;
    bg_wav.size = 0;
    bg_wav.pos  = 0;
    pthread_mutex_unlock(&bg_mutex);
    bg_playlist_num = 0;
}

void sound_stop_effects(void) {
    pthread_mutex_lock(&pcm_mutex);
    for(int i = 0; i < pcm_playlist_num; i++)
        free(pcm_playlist[i].data);
    pcm_playlist_num = 0;
    pthread_mutex_unlock(&pcm_mutex);
}

void sound_set_volume_bg(float volume) {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    bg_volume = volume;
    pthread_mutex_lock(&bg_mutex);
    bg_wav.vol_left  = volume;
    bg_wav.vol_right = volume;
    pthread_mutex_unlock(&bg_mutex);
}

void sound_resume_bg(void) {
    if (music_run) return;
    music_run       = true;
    bg_playlist_num = 0;
    const char *path = sound_get_bg_mp3_path(bg_playlist[0]);
    if (path) {
        wav_t new_bg = load_mp3_file(path);
        new_bg.vol_left  = bg_volume;
        new_bg.vol_right = bg_volume;
        pthread_mutex_lock(&bg_mutex);
        free(bg_wav.data);
        bg_wav = new_bg;
        pthread_mutex_unlock(&bg_mutex);
    }
}

bool sound_play_bg(enum mp3_sound sound[16]) {
    if (!sound) return false;
    music_run = true;
    bg_playlist_num = 0;
    for (int i = 0; i < 16; i++)
        bg_playlist[i] = sound[i];
    const char *path = sound_get_bg_mp3_path(bg_playlist[0]);
    if (path) {
        wav_t new_bg = load_mp3_file(path);
        new_bg.vol_left  = bg_volume;
        new_bg.vol_right = bg_volume;
        pthread_mutex_lock(&bg_mutex);
        free(bg_wav.data);
        bg_wav = new_bg;
        pthread_mutex_unlock(&bg_mutex);
    }
    return true;
}
#endif
