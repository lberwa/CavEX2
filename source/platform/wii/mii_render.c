/*
	Copyright (c) 2026 lberwa

	This file is part of CavEX.

	CavEX is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX.  If not, see <http://www.gnu.org/licenses/>.
*/

/* Round Miis on the Wii with MiiKit (source/miikit, CC0): the face models
 * from the NAND (needs <ahb_access/>) or sd:/mii/RFL_Res.dat, MiiKit's own
 * body (arms and legs swing like the player model's), a few built Miis
 * kept (one face expression each, about 70 KB). Included by
 * platform/mii_render.c. */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <gccore.h>

/* MiiKit itself is compiled in platform/mii_wii_*.c */
#include "../../miikit/miidraw.h"

/* wii/gfx.c */
void gfx_wii_restore_draw_state(void);

#define MII_CACHE 8
#define MODEL_FEET (-28.0F)
#define MODEL_HEIGHT 32.0F

static mii_res res;
static int res_state; /* 0 not tried, 1 loaded, -1 not available */
static mii_cache* parts_cache;

static struct {
	bool used, failed;
	uint8_t key[MII_RENDER_LEN];
	uint32_t last_use;
	mii_model model;
} cache[MII_CACHE];
static uint32_t use_counter;

bool mii_render_available(void) {
	if(res_state == 0) {
		int r = mii_res_load_nand(&res);
		if(r < 0) {
			printf("[mii] faces from the NAND: %s\n", mii_strerror(r));
			r = mii_res_load(&res, NULL);
		}
		if(r < 0)
			printf("[mii] no faces (%s): skins only\n", mii_strerror(r));
		res_state = r < 0 ? -1 : 1;
		if(res_state > 0)
			parts_cache = mii_cache_new();
	}
	return res_state > 0;
}

static void entry_free(int i) {
	if(cache[i].used && !cache[i].failed)
		mii_model_free(&cache[i].model);
	cache[i].used = false;
	cache[i].failed = false;
}

/* the built Mii, building it on first use; NULL if it cannot be built */
static mii_model* model_for(const uint8_t* key) {
	int slot = -1;
	for(int i = 0; i < MII_CACHE; i++) {
		if(cache[i].used && !memcmp(cache[i].key, key, MII_RENDER_LEN)) {
			cache[i].last_use = ++use_counter;
			return cache[i].failed ? NULL : &cache[i].model;
		}
	}
	/* a free entry, or the one unused the longest */
	for(int i = 0; i < MII_CACHE; i++) {
		if(!cache[i].used) {
			slot = i;
			break;
		}
		if(slot < 0 || cache[i].last_use < cache[slot].last_use)
			slot = i;
	}
	if(cache[slot].used) {
		/* it may still be drawn this frame */
		GX_DrawDone();
		entry_free(slot);
	}

	mii m;
	mii_unpack(key, &m);
	mii_model_opts opts;
	memset(&opts, 0, sizeof(opts));
	opts.mask_size = 64;
	opts.expressions = MII_EXPR_BIT(MII_EXPR_NORMAL);
	opts.cache = parts_cache;
	cache[slot].used = true;
	cache[slot].last_use = ++use_counter;
	memcpy(cache[slot].key, key, MII_RENDER_LEN);
	int r = mii_model_build(&res, &m, &opts, &cache[slot].model);
	cache[slot].failed = r < 0;
	if(r < 0) {
		printf("[mii] cannot build a Mii: %s\n", mii_strerror(r));
		return NULL;
	}
	return &cache[slot].model;
}

void mii_render_prepare(const uint8_t* key) {
	if(key && mii_render_available())
		model_for(key);
}

/* cglm's column-major 4x4 to libogc's row-major 3x4 */
static void to_mtx(float in[4][4], Mtx out) {
	for(int r = 0; r < 3; r++)
		for(int c = 0; c < 4; c++)
			out[r][c] = in[c][r];
}

static float rad(float deg) {
	return deg * (float)M_PI / 180.0F;
}

bool mii_render_player(const uint8_t* key, float mv[4][4], float head_pitch,
					   float head_yaw, float foot_angle, float arm_left,
					   float arm_right, float hand[3]) {
	if(!key || !mii_render_available())
		return false;
	mii_model* model = model_for(key);
	if(!model)
		return false;
	static bool told;
	if(!told) {
		told = true;
		printf("[mii] drawing round Miis\n");
	}

	/* every Mii as tall as the player model, feet on its feet */
	float top, half_width;
	mii_model_bounds(model, 0, &top, &half_width);
	float s = top > 0.0F ? MODEL_HEIGHT / top : 1.0F;
	/* scaled by s, moved down to the model's feet */
	Mtx place;
	guMtxScale(place, s, s, s);
	place[1][3] = MODEL_FEET;

	/* MiiKit's side 0 is at +X: the player model's left arm and leg */
	mii_pose pose;
	memset(&pose, 0, sizeof(pose));
	pose.expression = MII_EXPR_NORMAL;
	pose.head_yaw = rad(head_yaw);
	pose.head_pitch = -rad(head_pitch);
	pose.arm_swing[0] = -rad(arm_left);
	pose.arm_swing[1] = -rad(arm_right);
	pose.leg_swing[0] = rad(foot_angle);
	pose.leg_swing[1] = -rad(foot_angle);

	Mtx view;
	to_mtx(mv, view);
	mii_draw(model, &pose, view, place);
	gfx_wii_restore_draw_state();

	if(hand) {
		hand[0] = -model->shoulder[0] * s;
		hand[1] = model->shoulder[1] * s + MODEL_FEET;
		hand[2] = model->shoulder[2] * s;
	}
	return true;
}
