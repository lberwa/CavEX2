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

/* Nintendo DS display lists.
 *
 * Vertices are recorded in the same packed 11 byte layout as on the Wii
 * (position 3x int16 with 8 fractional bits, light index, texcoord
 * 2x uint16). On the first render a finished list is converted into a
 * packed geometry command list (BEGIN, COLOR, TEX_COORD, VERTEX16, four
 * command ids per word) that is sent to the geometry FIFO by DMA, so drawing
 * costs almost no CPU time. The recorded vertices are freed afterwards.
 *
 * Colors depend on the light table (daytime, hurt flash). The positions of
 * all color parameters in the command list are kept together with their
 * light index, so a light change only rewrites those words instead of
 * rebuilding the list.
 *
 * Lists drawn with the texture matrix active (animated water and lava) are
 * submitted by the CPU (gfx_ds_draw_vertices) and keep their vertices. */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include <nds.h>

#include "../displaylist.h"

#define DISPLAYLIST_VERTEX_SIZE 11
/* texture coordinate inset at quad edges, 1/16 texel units (8 = half a
 * texel), see ds_build_commands */
#define DS_TEXCOORD_INSET 8

void gfx_ds_draw_vertices(const uint8_t* data, size_t vertex_count);
uint32_t gfx_ds_light_stamp(void);
const uint16_t* gfx_ds_light_table(void);
bool gfx_ds_list_texcoord_factors(int32_t* fs, int32_t* ft);
void gfx_ds_call_list(const uint32_t* list, size_t vertex_count);
void gfx_ds_rebind_texture(void);
bool tex_ds_block_tile(uint16_t atlas_x, uint16_t atlas_y, uint32_t* param,
					   uint16_t* origin_x, uint16_t* origin_y);
uint32_t tex_ds_tiles_palette(void);

static void ds_free_commands(struct displaylist* l);

/* statistics for the gfx log line (ds/gfx.c) */
unsigned gfx_ds_lists_built;
/* heap bytes held by all display lists: command lists (incl. color patch
 * tables) and recorded raw vertices (memory statistics) */
size_t gfx_ds_cmd_bytes;
size_t gfx_ds_raw_bytes;
unsigned gfx_ds_lists_no_mem;
extern u64 gfx_ds_prof_build;

/* --- command packer ------------------------------------------------------ */

struct ds_packer {
	struct displaylist* l;
	size_t words; /* used words in l->ds_cmds, including the length word */
	uint8_t cmds[4];
	int cmd_count;
	uint32_t params[8];
	int16_t param_light[8]; /* light index of a COLOR parameter, else -1 */
	int param_count;
	bool failed;
};

static bool ds_packer_reserve(struct ds_packer* p, size_t extra) {
	struct displaylist* l = p->l;
	if(p->words + extra <= l->ds_capacity)
		return true;

	size_t capacity = (p->words + extra) * 5 / 4 + 64;
	uint32_t* tmp = realloc(l->ds_cmds, capacity * sizeof(uint32_t));
	if(!tmp) {
		p->failed = true;
		return false;
	}

	gfx_ds_cmd_bytes += (capacity - l->ds_capacity) * sizeof(uint32_t);
	l->ds_cmds = tmp;
	l->ds_capacity = capacity;
	return true;
}

/* Remembers that word offset holds the color of light index. */
static void ds_packer_patch(struct ds_packer* p, size_t offset, int light) {
	struct displaylist* l = p->l;

	if(l->ds_patch_count == l->ds_patch_capacity) {
		size_t capacity = l->ds_patch_capacity * 3 / 2 + 32;
		uint32_t* tmp = realloc(l->ds_patch, capacity * sizeof(uint32_t));
		if(!tmp) {
			p->failed = true;
			return;
		}
		gfx_ds_cmd_bytes
			+= (capacity - l->ds_patch_capacity) * sizeof(uint32_t);
		l->ds_patch = tmp;
		l->ds_patch_capacity = capacity;
	}

	l->ds_patch[l->ds_patch_count++] = ((uint32_t)offset << 8) | (uint8_t)light;
}

static void ds_packer_flush(struct ds_packer* p) {
	if(!p->cmd_count)
		return;

	while(p->cmd_count < 4)
		p->cmds[p->cmd_count++] = FIFO_NOP;

	if(p->failed || !ds_packer_reserve(p, 1 + p->param_count)) {
		/* drop the group; the counters must still be reset, otherwise the
		 * next command writes past cmds[] / params[] */
		p->cmd_count = 0;
		p->param_count = 0;
		return;
	}

	uint32_t* out = p->l->ds_cmds + p->words;
	*out++ = FIFO_COMMAND_PACK(p->cmds[0], p->cmds[1], p->cmds[2], p->cmds[3]);
	for(int k = 0; k < p->param_count; k++) {
		*out++ = p->params[k];
		if(p->param_light[k] >= 0)
			ds_packer_patch(p, p->words + 1 + k, p->param_light[k]);
	}

	p->words += 1 + p->param_count;
	p->cmd_count = 0;
	p->param_count = 0;
}

static void ds_packer_cmd(struct ds_packer* p, uint8_t cmd, uint32_t a,
						  uint32_t b, int param_count, int light) {
	if(p->failed)
		return;

	if(p->cmd_count == 4)
		ds_packer_flush(p);

	p->cmds[p->cmd_count++] = cmd;
	if(param_count > 0) {
		p->param_light[p->param_count] = light;
		p->params[p->param_count++] = a;
	}
	if(param_count > 1) {
		p->param_light[p->param_count] = -1;
		p->params[p->param_count++] = b;
	}
}

static inline uint32_t ds_texcoord_fixed(uint16_t raw, int32_t factor) {
	return (uint32_t)(uint16_t)(int16_t)(((int64_t)raw * factor) >> 16);
}

static void ds_free_commands(struct displaylist* l) {
	gfx_ds_cmd_bytes -= (l->ds_capacity + l->ds_patch_capacity)
		* sizeof(uint32_t);
	if(l->ds_cmds)
		free(l->ds_cmds);
	if(l->ds_patch)
		free(l->ds_patch);
	l->ds_cmds = NULL;
	l->ds_capacity = 0;
	l->ds_patch = NULL;
	l->ds_patch_count = 0;
	l->ds_patch_capacity = 0;
	l->ds_valid = false;
}

/* Tile of a quad from its smallest atlas coordinates (see tex_ds_block_tile). */
static bool ds_quad_tile(const uint8_t* v, uint32_t* param, uint16_t* ox,
						 uint16_t* oy) {
	uint16_t s_min = 0xFFFF, t_min = 0xFFFF;
	for(int k = 0; k < 4; k++) {
		uint16_t s, t;
		memcpy(&s, v + k * DISPLAYLIST_VERTEX_SIZE + 7, 2);
		memcpy(&t, v + k * DISPLAYLIST_VERTEX_SIZE + 9, 2);
		if(s < s_min)
			s_min = s;
		if(t < t_min)
			t_min = t;
	}
	return tex_ds_block_tile(s_min, t_min, param, ox, oy);
}

/* Converts the recorded vertices into a command list. On success the
 * recorded vertices are freed. */
static void ds_build_commands(struct displaylist* l, int32_t fs, int32_t ft,
							  uint32_t light_stamp) {
	struct ds_packer p = {.l = l, .words = 1};
	const uint16_t* light = gfx_ds_light_table();
	const uint8_t* data = l->data;
	size_t vertex_count = l->index / DISPLAYLIST_VERTEX_SIZE;
	int last_light = -1;

	l->ds_valid = false;
	l->ds_patch_count = 0;

	/* Block tiles: each quad samples its own repeating 16x16 tile, texture
	 * coordinates relative to the tile. Only if every quad of the list has
	 * a tile; a list is never mixed with the atlas. */
	bool tiled = l->ds_tiled;
	for(size_t q = 0; tiled && q + 3 < vertex_count; q += 4) {
		uint32_t param;
		uint16_t ox, oy;
		tiled = ds_quad_tile(data + q * DISPLAYLIST_VERTEX_SIZE, &param, &ox,
							 &oy);
	}
	uint32_t last_param = 0;
	if(tiled)
		ds_packer_cmd(&p, FIFO_PAL_FORMAT, tex_ds_tiles_palette(), 0, 1, -1);

	ds_packer_cmd(&p, FIFO_BEGIN, GL_QUADS, 0, 1, -1);

	for(size_t q = 0; q + 3 < vertex_count; q += 4) {
		const uint8_t* v = data + q * DISPLAYLIST_VERTEX_SIZE;
		int16_t ts[4], tt[4];

		if(tiled) {
			uint32_t param;
			uint16_t ox, oy;
			ds_quad_tile(v, &param, &ox, &oy);
			if(param != last_param) {
				/* the DSi applies a new texture parameter only to polygons
				 * started by a following BEGIN_VTXS (melonDS applies it at
				 * once): without it every quad of the list used the first
				 * quad's tile */
				ds_packer_cmd(&p, FIFO_TEX_FORMAT, param, 0, 1, -1);
				ds_packer_cmd(&p, FIFO_BEGIN, GL_QUADS, 0, 1, -1);
				last_param = param;
			}
			/* tile texels, 12.4 fixed point; no inset needed, a coordinate
			 * past the edge repeats into the same tile */
			for(int k = 0; k < 4; k++) {
				uint16_t s, t;
				memcpy(&s, v + k * DISPLAYLIST_VERTEX_SIZE + 7, 2);
				memcpy(&t, v + k * DISPLAYLIST_VERTEX_SIZE + 9, 2);
				ts[k] = (int16_t)((s - ox) * 16);
				tt[k] = (int16_t)((t - oy) * 16);
			}
			goto emit;
		}

		for(int k = 0; k < 4; k++) {
			uint16_t s, t;
			memcpy(&s, v + k * DISPLAYLIST_VERTEX_SIZE + 7, 2);
			memcpy(&t, v + k * DISPLAYLIST_VERTEX_SIZE + 9, 2);
			ts[k] = (int16_t)ds_texcoord_fixed(s, fs);
			tt[k] = (int16_t)ds_texcoord_fixed(t, ft);
		}

		/* The block atlas has no borders between its tiles on the DS. At a
		 * face edge the per pixel texture coordinate (perspective corrected,
		 * limited precision) can overshoot into the neighbour tile: thin
		 * lines of a foreign color along the block edges, or of the sky where
		 * the neighbour texel is transparent and the alpha test drops the
		 * pixel. Pull the quad's coordinates inwards by half a texel so the
		 * edge samples the middle of the edge texel. Coordinates are 12.4
		 * fixed point, DS_TEXCOORD_INSET is in 1/16 texel. */
		int16_t s_min = ts[0], s_max = ts[0], t_min = tt[0], t_max = tt[0];
		for(int k = 1; k < 4; k++) {
			if(ts[k] < s_min) s_min = ts[k];
			if(ts[k] > s_max) s_max = ts[k];
			if(tt[k] < t_min) t_min = tt[k];
			if(tt[k] > t_max) t_max = tt[k];
		}
		for(int k = 0; k < 4; k++) {
			if(s_max - s_min > 2 * DS_TEXCOORD_INSET) {
				if(ts[k] == s_min) ts[k] += DS_TEXCOORD_INSET;
				else if(ts[k] == s_max) ts[k] -= DS_TEXCOORD_INSET;
			}
			if(t_max - t_min > 2 * DS_TEXCOORD_INSET) {
				if(tt[k] == t_min) tt[k] += DS_TEXCOORD_INSET;
				else if(tt[k] == t_max) tt[k] -= DS_TEXCOORD_INSET;
			}
		}

	emit:
		for(int k = 0; k < 4; k++) {
			const uint8_t* d = v + k * DISPLAYLIST_VERTEX_SIZE;
			uint16_t x, y, z;
			memcpy(&x, d + 0, 2);
			memcpy(&y, d + 2, 2);
			memcpy(&z, d + 4, 2);

			/* faces mostly share one light value, send it only on change */
			int light_index = d[6];
			if(light_index != last_light) {
				ds_packer_cmd(&p, FIFO_COLOR, light[light_index], 0, 1,
							  light_index);
				last_light = light_index;
			}

			ds_packer_cmd(&p, FIFO_TEX_COORD,
						  (uint32_t)(uint16_t)ts[k]
							  | ((uint32_t)(uint16_t)tt[k] << 16),
						  0, 1, -1);
			ds_packer_cmd(&p, FIFO_VERTEX16, ((uint32_t)y << 16) | x, z, 2,
						  -1);
		}
	}

	ds_packer_flush(&p);

	if(p.failed || !l->ds_cmds) {
		/* out of memory (expected: the client loads chunks until malloc
		 * fails): drop the buffers, the list is drawn by the CPU instead */
		ds_free_commands(l);
		gfx_ds_lists_no_mem++;
		/* do not retry every frame, only after the next light change */
		l->ds_no_mem = true;
		l->ds_light = light_stamp;
		return;
	}

	l->ds_no_mem = false;
	gfx_ds_lists_built++;

	l->ds_cmds[0] = p.words - 1;
	/* the list is sent by DMA, which bypasses the data cache */
	DC_FlushRange(l->ds_cmds, p.words * sizeof(uint32_t));

	l->ds_valid = true;
	l->ds_tiles_used = tiled;
	l->ds_light = light_stamp;
	l->ds_fs = fs;
	l->ds_ft = ft;
	l->ds_vertices = vertex_count;

	/* the command list replaces the recorded vertices */
	gfx_ds_raw_bytes -= l->length;
	free(l->data);
	l->data = NULL;
}

/* Rewrites the colors of a built list for the current light table. */
static void ds_patch_colors(struct displaylist* l, uint32_t light_stamp) {
	const uint16_t* light = gfx_ds_light_table();
	uint32_t* cmds = l->ds_cmds;

	for(size_t k = 0; k < l->ds_patch_count; k++) {
		uint32_t e = l->ds_patch[k];
		cmds[e >> 8] = light[e & 0xFF];
	}

	DC_FlushRange(cmds, (cmds[0] + 1) * sizeof(uint32_t));
	l->ds_light = light_stamp;
}

void displaylist_init(struct displaylist* l, size_t vertices,
					  size_t vertex_size) {
	assert(l && vertices > 0 && vertex_size > 0);

	l->length = vertices * DISPLAYLIST_VERTEX_SIZE;
	l->data = NULL;
	l->index = 0;
	l->finished = false;
	l->failed = false;
	l->ds_cmds = NULL;
	l->ds_capacity = 0;
	l->ds_patch = NULL;
	l->ds_patch_count = 0;
	l->ds_patch_capacity = 0;
	l->ds_vertices = 0;
	l->ds_valid = false;
	l->ds_no_mem = false;
	l->ds_tiled = false;
	l->ds_tiles_used = false;
}

void displaylist_destroy(struct displaylist* l) {
	assert(l);

	if(l->data) {
		gfx_ds_raw_bytes -= l->length;
		free(l->data);
	}

	l->data = NULL;
	l->failed = false;
	ds_free_commands(l);
}

void displaylist_reset(struct displaylist* l) {
	assert(l && !l->finished);
	l->index = 0;
	l->failed = false;
	l->ds_valid = false; /* keep the buffers for the next build */
}

void displaylist_finalize(struct displaylist* l, uint16_t vtxcnt) {
	assert(l && !l->finished && l->data);
	(void)vtxcnt; /* derived from index at draw time */
	l->finished = true;
	l->ds_valid = false; /* built lazily on the first render */
	l->ds_no_mem = false;
}

void displaylist_pos(struct displaylist* l, int16_t x, int16_t y, int16_t z) {
	assert(l && !l->finished);

	if(l->failed)
		return;

	if(!l->data) {
		l->data = malloc(l->length);
		if(!l->data) {
			l->failed = true;
			return;
		}
		gfx_ds_raw_bytes += l->length;
	}

	if(l->index + DISPLAYLIST_VERTEX_SIZE > l->length) {
		size_t length = l->length * 5 / 4 + DISPLAYLIST_VERTEX_SIZE;
		void* tmp = realloc(l->data, length);
		if(!tmp) {
			gfx_ds_raw_bytes -= l->length;
			free(l->data);
			l->data = NULL;
			l->failed = true;
			return;
		}
		gfx_ds_raw_bytes += length - l->length;
		l->data = tmp;
		l->length = length;
	}

	uint8_t* p = (uint8_t*)l->data + l->index;
	memcpy(p + 0, &x, 2);
	memcpy(p + 2, &y, 2);
	memcpy(p + 4, &z, 2);
	l->index += 6;
}

void displaylist_color(struct displaylist* l, uint8_t index) {
	assert(l && !l->finished);
	if(l->failed || !l->data)
		return;
	((uint8_t*)l->data)[l->index++] = index;
}

void displaylist_texcoord(struct displaylist* l, uint16_t s, uint16_t t) {
	assert(l && !l->finished);
	if(l->failed || !l->data)
		return;
	uint8_t* p = (uint8_t*)l->data + l->index;
	memcpy(p + 0, &s, 2);
	memcpy(p + 2, &t, 2);
	l->index += 4;
}

void displaylist_render(struct displaylist* l) {
	assert(l);

	if(!l->finished || l->failed)
		return;

	int32_t fs, ft;
	bool bakeable = gfx_ds_list_texcoord_factors(&fs, &ft);
	uint32_t light_stamp = gfx_ds_light_stamp();

	if(l->ds_valid) {
		/* texcoords of a built list are fixed; the texture matrix case never
		 * builds one, and chunk lists always use the same atlas */
		if(l->ds_light != light_stamp) {
			u64 t0 = tickGetCount();
			ds_patch_colors(l, light_stamp);
			gfx_ds_prof_build += tickGetCount() - t0;
		}
		gfx_ds_call_list(l->ds_cmds, l->ds_vertices);
		if(l->ds_tiles_used)
			gfx_ds_rebind_texture();
		return;
	}

	if(!l->data || l->index < 4 * DISPLAYLIST_VERTEX_SIZE)
		return;

	size_t vertex_count = l->index / DISPLAYLIST_VERTEX_SIZE;

	if(bakeable && !(l->ds_no_mem && l->ds_light == light_stamp)) {
		u64 t0 = tickGetCount();
		ds_build_commands(l, fs, ft, light_stamp);
		gfx_ds_prof_build += tickGetCount() - t0;
		if(l->ds_valid) {
			gfx_ds_call_list(l->ds_cmds, l->ds_vertices);
			if(l->ds_tiles_used)
				gfx_ds_rebind_texture();
			return;
		}
	}

	/* texture matrix active or out of memory: CPU submission */
	gfx_ds_draw_vertices(l->data, vertex_count);
}

/* Number of vertices the list draws (for the per chunk geometry budget). */
size_t displaylist_ds_vertex_count(struct displaylist* l) {
	if(!l->finished || l->failed)
		return 0;
	if(l->ds_valid)
		return l->ds_vertices;
	return l->data ? l->index / DISPLAYLIST_VERTEX_SIZE : 0;
}

void displaylist_render_immediate(struct displaylist* l, uint16_t vtxcnt) {
	assert(l);
	if(l->failed || !l->data)
		return;

	size_t available = l->index / DISPLAYLIST_VERTEX_SIZE;
	gfx_ds_draw_vertices(l->data, vtxcnt < available ? vtxcnt : available);
}
