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

/* Round Miis on the PC: the PC has no Mii faces, so it draws the finished
 * Mii a Wii sent along with the skin (game/mii_parts.h). The posing is
 * MiiKit's mii_draw for its own body (source/miikit/miidraw.c), the light
 * too (one white light at (-900, 1100, 1400) in view space, grey ambient);
 * worked out on the CPU and drawn through the game's shader. Included by
 * platform/mii_render.c. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <GL/glew.h>

#include "../../cglm/cglm.h"
#include "../../game/mii_parts.h"
#include "../gfx.h"
#include "../texture.h"

/* pc/gfx.c */
void gfx_pc_draw_triangles(size_t vertex_count, const float* vertices,
						   const uint8_t* colors, const float* texcoords);

#define MII_CACHE 16
#define MODEL_FEET (-28.0F)
#define MODEL_HEIGHT 32.0F
#define HEAD_TOP 72.0F /* MiiKit: the tallest hair above the chin */

/* MiiKit's parts (MII_PART_* / MII_BODY_*) */
enum {
	P_BEARD, P_NOSE, P_FOREHEAD, P_HAIR, P_CAP, P_FACELINE, P_MASK, P_NOSELINE,
	P_GLASS, P_TORSO, P_HIPS, P_LEG, P_SHOE, P_ARM, P_HAND, P_NECK,
};

static struct {
	bool used;
	uint8_t key[MII_RENDER_LEN];
	uint32_t last_use;
	struct mii_parts parts;
	struct tex_gfx tex[MII_PARTS_TEXTURES];
	bool tex_ok[MII_PARTS_TEXTURES];
} cache[MII_CACHE];
static uint32_t use_counter;
static struct tex_gfx white;
static bool white_ok;

/* scratch for one part's triangles */
static float* v_pos;
static float* v_uv;
static uint8_t* v_col;
static size_t v_cap;

bool mii_render_available(void) {
	return true;
}

void mii_render_prepare(const uint8_t* mii) { }

bool mii_render_export(const uint8_t* mii, uint8_t** blob, size_t* len) {
	return false;
}

static void entry_free(int i) {
	if(!cache[i].used)
		return;
	for(int t = 0; t < MII_PARTS_TEXTURES; t++)
		if(cache[i].tex_ok[t])
			tex_gfx_unload(&cache[i].tex[t]);
	mii_parts_free(&cache[i].parts);
	memset(&cache[i], 0, sizeof(cache[i]));
}

void mii_render_set_parts(const uint8_t* mii, const uint8_t* blob,
						  size_t len) {
	if(!mii || !blob)
		return;
	struct mii_parts p;
	if(!mii_parts_parse(blob, len, &p)) {
		printf("[mii] parts refused\n");
		return;
	}
	int slot = -1;
	for(int i = 0; i < MII_CACHE && slot < 0; i++)
		if(cache[i].used && !memcmp(cache[i].key, mii, MII_RENDER_LEN))
			slot = i;
	for(int i = 0; i < MII_CACHE && slot < 0; i++)
		if(!cache[i].used)
			slot = i;
	if(slot < 0) {
		slot = 0;
		for(int i = 1; i < MII_CACHE; i++)
			if(cache[i].last_use < cache[slot].last_use)
				slot = i;
	}
	entry_free(slot);
	cache[slot].used = true;
	cache[slot].last_use = ++use_counter;
	memcpy(cache[slot].key, mii, MII_RENDER_LEN);
	cache[slot].parts = p;
	for(int t = 0; t < MII_PARTS_TEXTURES; t++) {
		const struct mii_parts_tex* pt = &p.tex[t];
		if(!pt->w)
			continue;
		uint8_t* rgba = malloc((size_t)pt->w * pt->h * 4);
		if(!rgba)
			continue;
		mii_parts_rgba(pt, rgba);
		/* takes rgba */
		tex_gfx_load(&cache[slot].tex[t], rgba, pt->w, pt->h, TEX_FMT_RGBA32,
					 true);
		/* GX's wrap modes: the glasses are one lens, mirrored */
		static const GLint wrap[3]
			= {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};
		glBindTexture(GL_TEXTURE_2D, cache[slot].tex[t].id);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap[pt->wrap_s]);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap[pt->wrap_t]);
		glBindTexture(GL_TEXTURE_2D, 0);
		cache[slot].tex_ok[t] = true;
	}
}

static bool reserve(size_t corners) {
	if(corners <= v_cap)
		return true;
	float* p = realloc(v_pos, corners * 3 * sizeof(float));
	if(p)
		v_pos = p;
	float* u = realloc(v_uv, corners * 2 * sizeof(float));
	if(u)
		v_uv = u;
	uint8_t* c = realloc(v_col, corners * 4);
	if(c)
		v_col = c;
	if(!p || !u || !c)
		return false;
	v_cap = corners;
	return true;
}

/* one part: m places it in the player model's space, mv is the view */
static void draw_part(int e, int part, mat4 mv, mat4 m, vec3 light) {
	const struct mii_parts_mesh* mesh = &cache[e].parts.part[part];
	if(!mesh->nverts || !mesh->corners || !reserve(mesh->corners))
		return;

	/* view space for the light: positions by mv * m, normals by its
	 * inverse transpose */
	mat4 mvm, inv;
	glm_mat4_mul(mv, m, mvm);
	glm_mat4_inv(mvm, inv);
	mat3 nrm;
	glm_mat4_pick3t(inv, nrm);

	bool textured = mesh->tex >= 0 && cache[e].tex_ok[mesh->tex];
	uint8_t mat[3] = {255, 255, 255};
	if(!textured) {
		mat[0] = (uint8_t)(mesh->color >> 24);
		mat[1] = (uint8_t)(mesh->color >> 16);
		mat[2] = (uint8_t)(mesh->color >> 8);
	}
	float pscale = 1.0F / (float)(1 << mesh->pos_frac);
	float sscale = 1.0F / (float)(1 << mesh->st_frac);

	for(uint32_t k = 0; k < mesh->corners; k++) {
		uint16_t i = mesh->idx[k];
		vec4 p = {mesh->pos[i * 3] * pscale, mesh->pos[i * 3 + 1] * pscale,
				  mesh->pos[i * 3 + 2] * pscale, 1.0F};
		vec4 pm, pv;
		glm_mat4_mulv(m, p, pm);
		glm_mat4_mulv(mvm, p, pv);
		v_pos[k * 3] = pm[0];
		v_pos[k * 3 + 1] = pm[1];
		v_pos[k * 3 + 2] = pm[2];
		v_uv[k * 2] = mesh->st[i * 2] * sscale;
		v_uv[k * 2 + 1] = mesh->st[i * 2 + 1] * sscale;

		vec3 n = {mesh->nrm[i * 3] / 64.0F, mesh->nrm[i * 3 + 1] / 64.0F,
				  mesh->nrm[i * 3 + 2] / 64.0F};
		vec3 nv, l;
		glm_mat3_mulv(nrm, n, nv);
		glm_vec3_normalize(nv);
		glm_vec3_sub(light, pv, l);
		glm_vec3_normalize(l);
		float d = glm_vec3_dot(nv, l);
		/* RFL: grey ambient 112 plus a light of 170, clamped */
		float lit = 112.0F / 255.0F + (d > 0.0F ? d : 0.0F) * 170.0F / 255.0F;
		if(lit > 1.0F)
			lit = 1.0F;
		for(int c = 0; c < 3; c++)
			v_col[k * 4 + c] = (uint8_t)(mat[c] * lit);
		v_col[k * 4 + 3] = 255;
	}

	gfx_bind_texture(textured ? &cache[e].tex[mesh->tex] : &white);
	gfx_matrix_modelview(mv);
	gfx_pc_draw_triangles(mesh->corners, v_pos, v_col, v_uv);
}

static float rad(float deg) {
	return deg * GLM_PIf / 180.0F;
}

bool mii_render_player(const uint8_t* key, float mv_in[4][4],
					   float head_pitch, float head_yaw, float foot_angle,
					   float arm_left, float arm_right, float hand[3]) {
	if(!key)
		return false;
	int e = -1;
	for(int i = 0; i < MII_CACHE && e < 0; i++)
		if(cache[i].used && !memcmp(cache[i].key, key, MII_RENDER_LEN))
			e = i;
	if(e < 0 || !cache[e].parts.part[P_FACELINE].nverts)
		return false;
	cache[e].last_use = ++use_counter;
	const struct mii_parts* p = &cache[e].parts;

	if(!white_ok) {
		uint8_t* px = malloc(4);
		if(!px)
			return false;
		memset(px, 255, 4);
		tex_gfx_load(&white, px, 1, 1, TEX_FMT_RGBA32, false);
		white_ok = true;
	}

	mat4 mv;
	glm_mat4_copy(mv_in, mv);
	/* every Mii as tall as the player model, feet on its feet */
	float top = p->head_y + HEAD_TOP;
	float s = top > 0.0F ? MODEL_HEIGHT / top : 1.0F;
	mat4 root;
	glm_translate_make(root, (vec3) {0.0F, MODEL_FEET, 0.0F});
	glm_scale_uni(root, s);

	/* the light in view space, as MiiKit puts it */
	vec4 lw = {-900.0F, 1100.0F, 1400.0F, 1.0F}, lv;
	glm_mat4_mulv(mv, lw, lv);
	vec3 light = {lv[0], lv[1], lv[2]};

	/* the pose as on the Wii (platform/wii/mii_render.c): side 0 is +X,
	 * the player model's left */
	float arm_swing[2] = {-rad(arm_left), -rad(arm_right)};
	float leg_swing[2] = {rad(foot_angle), -rad(foot_angle)};
	float sx = p->body_scale[0], sy = p->body_scale[1];
	mat4 m, part;

	gfx_lighting(false);
	gfx_cull_func(MODE_NONE);

	/* legs and shoes: from the hips, swinging about X */
	for(int side = 0; side < 2; side++) {
		float x = side ? -p->hip[0] : p->hip[0];
		glm_translate_to(root, (vec3) {x, p->hip[1], 0.0F}, m);
		glm_rotate_x(m, leg_swing[side], m);
		glm_scale_to(m, (vec3) {sx, sy, sx}, part);
		draw_part(e, P_LEG, mv, part, light);
		glm_translate_to(m, (vec3) {0.0F, -p->hip[1] + p->shoe[0] * sy, p->shoe[1]},
						 part);
		glm_scale(part, (vec3) {sx, sy, sx});
		draw_part(e, P_SHOE, mv, part, light);
	}
	/* hips and torso */
	glm_scale_to(root, (vec3) {sx, sy, sx}, part);
	draw_part(e, P_HIPS, mv, part, light);
	draw_part(e, P_TORSO, mv, part, light);
	/* arms out to the side a little, swinging about X; a hand at the end */
	for(int side = 0; side < 2; side++) {
		float x = side ? -p->shoulder[0] : p->shoulder[0];
		glm_translate_to(root, (vec3) {x, p->shoulder[1], p->shoulder[2]}, m);
		glm_rotate_z(m, side ? -0.12F : 0.12F, m);
		glm_rotate_x(m, -arm_swing[side], m);
		glm_scale_to(m, (vec3) {sx, sy, sx}, part);
		draw_part(e, P_ARM, mv, part, light);
		glm_translate_to(m, (vec3) {0.0F, -p->arm_len * sy, 0.0F}, part);
		glm_scale_uni(part, (sx + sy) / 2.0F);
		draw_part(e, P_HAND, mv, part, light);
	}
	/* neck and head */
	glm_translate_to(root, (vec3) {0.0F, p->head_y - 2.0F, 0.0F}, part);
	draw_part(e, P_NECK, mv, part, light);
	glm_translate_to(root, (vec3) {0.0F, p->head_y, 0.0F}, m);
	glm_rotate_y(m, rad(head_yaw), m);
	glm_rotate_x(m, rad(head_pitch), m);
	static const int opaque[] = {P_BEARD, P_NOSE, P_FOREHEAD,
								 P_HAIR,  P_CAP,  P_FACELINE};
	for(size_t i = 0; i < sizeof(opaque) / sizeof(opaque[0]); i++)
		draw_part(e, opaque[i], mv, m, light);
	/* the layers over the face write no depth */
	gfx_write_buffers(true, false, true);
	draw_part(e, P_MASK, mv, m, light);
	draw_part(e, P_NOSELINE, mv, m, light);
	draw_part(e, P_GLASS, mv, m, light);
	gfx_write_buffers(true, true, true);
	gfx_cull_func(MODE_BACK);

	if(hand) {
		hand[0] = -p->shoulder[0] * s;
		hand[1] = p->shoulder[1] * s + MODEL_FEET;
		hand[2] = p->shoulder[2] * s;
	}
	return true;
}
