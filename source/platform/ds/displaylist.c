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
 * Vertices are stored in the same packed 11 byte layout as on the Wii
 * (position 3x int16 with 8 fractional bits, light index, texcoord
 * 2x uint16) and are submitted by the CPU in gfx_ds_draw_vertices(). The
 * light table and texture coordinate scale depend on the state at draw time
 * (bound texture, hurt flash, texture matrix), so they cannot be baked into
 * a hardware command list. */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "../displaylist.h"

#define DISPLAYLIST_VERTEX_SIZE 11

void gfx_ds_draw_vertices(const uint8_t* data, size_t vertex_count);

void displaylist_init(struct displaylist* l, size_t vertices,
					  size_t vertex_size) {
	assert(l && vertices > 0 && vertex_size > 0);

	l->length = vertices * DISPLAYLIST_VERTEX_SIZE;
	l->data = NULL;
	l->index = 0;
	l->finished = false;
	l->failed = false;
}

void displaylist_destroy(struct displaylist* l) {
	assert(l);

	if(l->data)
		free(l->data);

	l->data = NULL;
	l->failed = false;
}

void displaylist_reset(struct displaylist* l) {
	assert(l && !l->finished);
	l->index = 0;
	l->failed = false;
}

void displaylist_finalize(struct displaylist* l, uint16_t vtxcnt) {
	assert(l && !l->finished && l->data);
	(void)vtxcnt; /* derived from index at draw time */
	l->finished = true;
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
	}

	if(l->index + DISPLAYLIST_VERTEX_SIZE > l->length) {
		size_t length = l->length * 5 / 4 + DISPLAYLIST_VERTEX_SIZE;
		void* tmp = realloc(l->data, length);
		if(!tmp) {
			free(l->data);
			l->data = NULL;
			l->failed = true;
			return;
		}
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

	if(l->finished && !l->failed && l->data)
		gfx_ds_draw_vertices(l->data, l->index / DISPLAYLIST_VERTEX_SIZE);
}

void displaylist_render_immediate(struct displaylist* l, uint16_t vtxcnt) {
	assert(l);
	if(l->failed || !l->data)
		return;

	size_t available = l->index / DISPLAYLIST_VERTEX_SIZE;
	gfx_ds_draw_vertices(l->data, vtxcnt < available ? vtxcnt : available);
}
