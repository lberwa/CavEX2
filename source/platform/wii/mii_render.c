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
#include <stdlib.h>
#include <string.h>

#include <gccore.h>

/* MiiKit itself is compiled in platform/mii_wii_*.c */
#include "../../miikit/miidraw.h"
#include "../../game/mii_parts.h"

typedef char mii_parts_count_check[(int)MII_PARTS == MII_PARTS_COUNT ? 1 : -1];
typedef char mii_parts_tex_check[(int)MII_TEX_COUNT == (int)MII_PARTS_TEX_MASK ? 1 : -1];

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

/* a part's triangles from its display list (MiiKit records strips and
 * triangle lists of indexed vertices: position, normal and coordinate
 * index alike, see record_part in miidraw.c); NULL if none */
static uint16_t* mesh_corners(const mii_mesh* m, uint32_t* corners) {
	*corners = 0;
	if(!m->count || !m->dl)
		return NULL;
	const uint8_t* d = m->dl;
	uint32_t size = m->lods ? m->lod_at[0] : m->dl_size;
	uint32_t w = m->nverts < 256 ? 1 : 2, at = 0, total = 0;
	/* first the number of corners */
	while(at + 3 <= size
		  && (d[at] == (GX_TRIANGLESTRIP | GX_VTXFMT0)
			  || d[at] == (GX_TRIANGLES | GX_VTXFMT0))) {
		uint32_t n = (uint32_t)(d[at + 1] << 8 | d[at + 2]);
		total += d[at] == (GX_TRIANGLES | GX_VTXFMT0) ? n : (n >= 3 ? 3 * (n - 2) : 0);
		at += 3 + n * 3 * w;
	}
	uint16_t* out = malloc(sizeof(uint16_t) * (total ? total : 1));
	if(!out)
		return NULL;
	at = 0;
	uint32_t k = 0;
	while(at + 3 <= size
		  && (d[at] == (GX_TRIANGLESTRIP | GX_VTXFMT0)
			  || d[at] == (GX_TRIANGLES | GX_VTXFMT0))) {
		bool strip = d[at] == (GX_TRIANGLESTRIP | GX_VTXFMT0);
		uint32_t n = (uint32_t)(d[at + 1] << 8 | d[at + 2]);
		const uint8_t* c = d + at + 3;
#define VERT(i) (w == 1 ? c[(i) * 3] : (uint16_t)(c[(i) * 6] << 8 | c[(i) * 6 + 1]))
		if(!strip) {
			for(uint32_t i = 0; i < n; i++)
				out[k++] = VERT(i);
		} else {
			/* every other triangle of a strip winds the other way */
			for(uint32_t i = 2; i < n; i++) {
				bool odd = (i - 2) & 1;
				out[k++] = VERT(odd ? i - 1 : i - 2);
				out[k++] = VERT(odd ? i - 2 : i - 1);
				out[k++] = VERT(i);
			}
		}
#undef VERT
		at += 3 + n * 3 * w;
	}
	*corners = k;
	return out;
}

static void tex_of(const mii_tex* t, struct mii_parts_tex* out) {
	if(!t->gx || t->w <= 0 || t->h <= 0)
		return;
	out->w = (uint16_t)t->w;
	out->h = (uint16_t)t->h;
	out->wrap_s = (uint8_t)t->wrap_s;
	out->wrap_t = (uint8_t)t->wrap_t;
	out->rgb5a3 = t->gx;
}

bool mii_render_export(const uint8_t* key, uint8_t** blob, size_t* len) {
	if(!key || !mii_render_available())
		return false;
	mii_model* model = model_for(key);
	if(!model)
		return false;
	struct mii_parts p;
	memset(&p, 0, sizeof(p));
	memcpy(p.body_scale, model->body_scale, sizeof(p.body_scale));
	p.head_y = model->head_y;
	memcpy(p.shoulder, model->shoulder, sizeof(p.shoulder));
	memcpy(p.hip, model->hip, sizeof(p.hip));
	p.arm_len = model->arm_len;
	memcpy(p.shoe, model->shoe, sizeof(p.shoe));
	for(int i = 0; i < MII_TEX_COUNT; i++)
		tex_of(&model->tex[i], &p.tex[i]);
	tex_of(&model->mask[MII_EXPR_NORMAL], &p.tex[MII_PARTS_TEX_MASK]);

	for(int i = 0; i < MII_PARTS; i++) {
		const mii_mesh* m = &model->part[i];
		struct mii_parts_mesh* o = &p.part[i];
		uint16_t* idx = m->pack ? mesh_corners(m, &o->corners) : NULL;
		if(!idx)
			continue;
		o->nverts = (uint16_t)m->nverts;
		o->pos_frac = (uint8_t)m->pos_frac;
		o->st_frac = (uint8_t)m->st_frac;
		o->color = m->color;
		/* the face's mask is drawn with the mask texture */
		o->tex = i == MII_PART_MASK ? MII_PARTS_TEX_MASK : (int8_t)m->tex;
		if(o->tex >= 0 && !p.tex[o->tex].w)
			o->tex = -1;
		o->flip = m->flip ? 1 : 0;
		/* the Wii is big-endian like the blob: the packed arrays as they are */
		o->pos = (int16_t*)m->pack;
		o->nrm = (int8_t*)(m->pack + m->pack_nrm);
		o->st = (int16_t*)(m->pack + m->pack_st);
		o->idx = idx;
	}
	bool ok = mii_parts_write(&p, blob, len);
	for(int i = 0; i < MII_PARTS; i++)
		free(p.part[i].idx);
	if(ok)
		printf("[mii] parts for other consoles: %u bytes\n", (unsigned)*len);
	else
		printf("[mii] no parts: over %u bytes or out of memory\n",
			   (unsigned)MII_PARTS_MAX);
	return ok;
}

void mii_render_set_parts(const uint8_t* mii, const uint8_t* blob,
						  size_t len) {
	/* the Wii builds its Miis itself */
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
