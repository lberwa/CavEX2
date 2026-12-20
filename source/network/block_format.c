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

#include <stdlib.h>
#include <string.h>

#include "block_format.h"

#define ID_BED 26
#define ID_PISTON_STICKY 29
#define ID_PISTON 33
#define ID_PISTON_HEAD 34
#define ID_CHEST 54
#define ID_DOOR_WOOD 64
#define ID_DOOR_IRON 71

#define IDX(x, y, z)                                                           \
	((size_t)(y) + (size_t)(z) * BF_HEIGHT + (size_t)(x) * BF_HEIGHT * BF_SIDE)

static uint8_t get(const uint8_t* m, size_t i) {
	return (m[i / 2] >> ((i % 2) * 4)) & 0xF;
}

static void set(uint8_t* m, size_t i, uint8_t v) {
	m[i / 2] = (uint8_t)((m[i / 2] & ~(0x0F << ((i % 2) * 4)))
						 | ((v & 0xF) << ((i % 2) * 4)));
}

enum block_format_source block_format_detect(bool has_marker,
											 int64_t last_update) {
	if(has_marker)
		return BF_CAVEX_B173;
	return last_update == 0 ? BF_CAVEX_OLD : BF_B173;
}

/* pistons: CavEX's enum side (+Y, -Y, -X, +X, -Z, +Z) <-> b1.7.3's facing
 * (-Y, +Y, -Z, +Z, -X, +X) */
static const uint8_t piston_to_b[6] = {1, 0, 4, 5, 2, 3};
static const uint8_t piston_from_b[6] = {1, 0, 4, 5, 2, 3};

static uint8_t piston_map(uint8_t m, const uint8_t* map) {
	uint8_t f = m & 7;
	return f < 6 ? (uint8_t)((m & 8) | map[f]) : m;
}

/* beds: 1 and 3 swapped (CavEX 1: head at +X, b1.7.3 1: head at -X) */
static uint8_t bed_map(uint8_t m) {
	uint8_t d = m & 3;
	if(d == 1 || d == 3)
		d ^= 2;
	return (uint8_t)((m & ~3) | d);
}

static bool is_door(uint8_t id) {
	return id == ID_DOOR_WOOD || id == ID_DOOR_IRON;
}

/* the top half above a door bottom at i, or (size_t)-1 */
static size_t door_top(const uint8_t* ids, const uint8_t* meta, size_t i) {
	if(i % BF_HEIGHT == BF_HEIGHT - 1 || ids[i + 1] != ids[i]
	   || !(get(meta, i + 1) & 8))
		return (size_t)-1;
	return i + 1;
}

void block_format_save(const uint8_t* ids, const uint8_t* meta, uint8_t* out,
					   uint32_t** hinges, size_t* hinge_count) {
	memcpy(out, meta, BF_BLOCKS / 2);
	*hinges = NULL;
	*hinge_count = 0;
	size_t cap = 0;

	for(size_t i = 0; i < BF_BLOCKS; i++) {
		uint8_t id = ids[i], m = get(meta, i);
		if(id == ID_PISTON || id == ID_PISTON_STICKY || id == ID_PISTON_HEAD) {
			set(out, i, piston_map(m, piston_to_b));
		} else if(id == ID_BED) {
			set(out, i, bed_map(m));
		} else if(is_door(id) && !(m & 8)) {
			/* CavEX: the bottom keeps the edge it shows (open: 4 | the
			 * swung edge), the top the hinge side (4) */
			size_t top = door_top(ids, meta, i);
			bool left = top != (size_t)-1 && (get(meta, top) & 4);
			bool open = (m & 4) != 0;
			uint8_t s = m & 3;
			uint8_t v = open ? (uint8_t)((s - (left ? 3 : 1)) & 3) : s;
			uint8_t b;
			if(!left)
				b = open ? (uint8_t)(4 | v) : v;
			else /* b1.7.3's mirrored door: opened and turned back */
				b = open ? s : (uint8_t)(4 | ((v + 3) & 3));
			set(out, i, b);
			if(top != (size_t)-1)
				set(out, top, (uint8_t)(b | 8));
			if(left) {
				if(*hinge_count == cap) {
					size_t ncap = cap ? cap * 2 : 8;
					uint32_t* t = realloc(*hinges, ncap * sizeof(uint32_t));
					if(!t)
						continue;
					*hinges = t;
					cap = ncap;
				}
				(*hinges)[(*hinge_count)++] = (uint32_t)i;
			}
		}
	}
}

static bool listed(const uint32_t* list, size_t n, size_t i) {
	for(size_t k = 0; k < n; k++)
		if(list[k] == i)
			return true;
	return false;
}

/* is the block at (x, y, z) opaque (outside the chunk: no) */
static bool opaque_at(const uint8_t* ids, bool (*opaque)(uint8_t), int x,
					  int y, int z) {
	if(x < 0 || x >= BF_SIDE || z < 0 || z >= BF_SIDE)
		return false;
	return opaque && opaque(ids[IDX(x, y, z)]);
}

static bool chest_at(const uint8_t* ids, int x, int y, int z) {
	return x >= 0 && x < BF_SIDE && z >= 0 && z < BF_SIDE
		&& ids[IDX(x, y, z)] == ID_CHEST;
}

/* CavEX's chest facing (0 -Z, 1 +X, 2 +Z, 3 -X), double-chest bits
 * (4: the anchor, 8: the right half at anchor + offset(facing)) */
#define CHEST_LEFT 4
#define CHEST_RIGHT 8

/* the chests of a Minecraft chunk: facing as b1.7.3 draws them (front at
 * +Z unless something opaque is there and not behind; across X likewise),
 * pairs of neighbours as double chests */
static void chests_from_b173(const uint8_t* ids, uint8_t* meta,
							 bool (*opaque)(uint8_t)) {
	static uint8_t done[BF_BLOCKS / 8];
	memset(done, 0, sizeof(done));
#define DONE(i) (done[(i) / 8] & (1 << ((i) % 8)))
#define MARK(i) (done[(i) / 8] |= (uint8_t)(1 << ((i) % 8)))
	for(int x = 0; x < BF_SIDE; x++) {
		for(int z = 0; z < BF_SIDE; z++) {
			for(int y = 0; y < BF_HEIGHT; y++) {
				size_t i = IDX(x, y, z);
				if(ids[i] != ID_CHEST || DONE(i))
					continue;
				MARK(i);
				if(chest_at(ids, x + 1, y, z) && !DONE(IDX(x + 1, y, z))) {
					/* along X: front toward +Z, or -Z if only +Z is blocked */
					bool n = opaque_at(ids, opaque, x, y, z - 1)
						|| opaque_at(ids, opaque, x + 1, y, z - 1);
					bool s = opaque_at(ids, opaque, x, y, z + 1)
						|| opaque_at(ids, opaque, x + 1, y, z + 1);
					uint8_t f = (s && !n) ? 0 : 2;
					size_t lo = i, hi = IDX(x + 1, y, z);
					MARK(hi);
					/* facing 2: right half at +X; facing 0: at -X */
					set(meta, f == 2 ? lo : hi, (uint8_t)(f | CHEST_LEFT));
					set(meta, f == 2 ? hi : lo, (uint8_t)(f | CHEST_RIGHT));
				} else if(chest_at(ids, x, y, z + 1)
						  && !DONE(IDX(x, y, z + 1))) {
					/* along Z: front toward +X, or -X if only +X is blocked */
					bool w = opaque_at(ids, opaque, x - 1, y, z)
						|| opaque_at(ids, opaque, x - 1, y, z + 1);
					bool e = opaque_at(ids, opaque, x + 1, y, z)
						|| opaque_at(ids, opaque, x + 1, y, z + 1);
					uint8_t f = (e && !w) ? 3 : 1;
					size_t lo = i, hi = IDX(x, y, z + 1);
					MARK(hi);
					/* facing 1: right half at -Z; facing 3: at +Z */
					set(meta, f == 1 ? hi : lo, (uint8_t)(f | CHEST_LEFT));
					set(meta, f == 1 ? lo : hi, (uint8_t)(f | CHEST_RIGHT));
				} else {
					bool n = opaque_at(ids, opaque, x, y, z - 1);
					bool s = opaque_at(ids, opaque, x, y, z + 1);
					bool w = opaque_at(ids, opaque, x - 1, y, z);
					bool e = opaque_at(ids, opaque, x + 1, y, z);
					/* b1.7.3's order: the X checks win over the Z ones */
					uint8_t f = 2;
					if(n && !s)
						f = 2;
					if(s && !n)
						f = 0;
					if(w && !e)
						f = 1;
					if(e && !w)
						f = 3;
					set(meta, i, f);
				}
			}
		}
	}
#undef DONE
#undef MARK
}

void block_format_load(enum block_format_source src, const uint8_t* ids,
					   uint8_t* meta, bool (*opaque)(uint8_t id),
					   const uint32_t* left_hinges, size_t hinge_count) {
	if(src == BF_CAVEX_OLD)
		return;
	for(size_t i = 0; i < BF_BLOCKS; i++) {
		uint8_t id = ids[i], m = get(meta, i);
		if(id == ID_PISTON || id == ID_PISTON_STICKY || id == ID_PISTON_HEAD) {
			set(meta, i, piston_map(m, piston_from_b));
		} else if(id == ID_BED) {
			set(meta, i, bed_map(m));
		} else if(is_door(id) && !(m & 8)) {
			size_t top = door_top(ids, meta, i);
			bool left = src == BF_CAVEX_B173 && left_hinges
				&& listed(left_hinges, hinge_count, i);
			uint8_t d = m & 3, bottom, hinge = left ? 4 : 0;
			if(!left)
				/* closed d stays d; open 4|d swings to d + 1 */
				bottom = (m & 4) ? (uint8_t)(4 | ((d + 1) & 3)) : d;
			else
				/* mirrored: 4|d is closed at d + 1, d is open at d */
				bottom = (m & 4) ? (uint8_t)((d + 1) & 3) : (uint8_t)(4 | d);
			set(meta, i, bottom);
			if(top != (size_t)-1)
				set(meta, top, (uint8_t)((bottom & 3) | hinge | 8));
		}
	}
	if(src == BF_B173)
		chests_from_b173(ids, meta, opaque);
}
