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

#ifndef DISPLAYLIST_H
#define DISPLAYLIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct displaylist {
	void* data;
	size_t length;
	size_t index;
	bool finished;
	bool failed;
#ifdef PLATFORM_PC
	int vbo;
#endif
#ifdef PLATFORM_DS
	/* packed geometry command list built from data (see ds/displaylist.c):
	 * word 0 = number of command words, then the commands */
	uint32_t* ds_cmds;
	size_t ds_capacity;    /* words allocated in ds_cmds */
	bool ds_valid;         /* ds_cmds matches data and the stamps below */
	bool ds_no_mem;        /* last build ran out of memory */
	uint32_t ds_light;     /* light table stamp the colors were baked with */
	int32_t ds_fs, ds_ft;  /* texture coordinate factors baked in */
	/* color parameters of ds_cmds: (word offset << 8) | light index */
	uint32_t* ds_patch;
	size_t ds_patch_count, ds_patch_capacity;
	size_t ds_vertices;    /* vertices in ds_cmds */
	/* set by the chunk mesher: block atlas quads that use the block tiles
	 * (repeating textures, see ds/displaylist.c) */
	bool ds_tiled;
	bool ds_tiles_used;    /* ds_cmds switch the texture (tile params) */
#endif
};

void displaylist_init(struct displaylist* l, size_t vertices,
					  size_t vertex_size);
void displaylist_destroy(struct displaylist* l);
void displaylist_reset(struct displaylist* l);
void displaylist_finalize(struct displaylist* l, uint16_t vtxcnt);
void displaylist_render(struct displaylist* l);
void displaylist_render_immediate(struct displaylist* l, uint16_t vtxcnt);

void displaylist_pos(struct displaylist* l, int16_t x, int16_t y, int16_t z);
void displaylist_color(struct displaylist* l, uint8_t index);
void displaylist_texcoord(struct displaylist* l, uint16_t s, uint16_t t);

#ifdef PLATFORM_DS
/* vertices drawn by a finished list (DS geometry budget) */
size_t displaylist_ds_vertex_count(struct displaylist* l);
#endif

#endif
