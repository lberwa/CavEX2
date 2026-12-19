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

/* Block metadata between CavEX's own encoding and Minecraft b1.7.3's
 * (block_format.c). Run: ./test_block_format */

#ifdef BLOCK_FORMAT_TESTING

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "block_format.h"

static int failures = 0, checks = 0;
#define CHECK(cond, ...)                                                       \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
			printf(__VA_ARGS__);                                               \
			printf("\n");                                                      \
		}                                                                      \
	} while(0)

#define IDX(x, y, z) ((size_t)(y) + (size_t)(z) * BF_HEIGHT + (size_t)(x) * BF_HEIGHT * BF_SIDE)

static uint8_t ids[BF_BLOCKS];
static uint8_t meta[BF_BLOCKS / 2];
static uint8_t out[BF_BLOCKS / 2];

static uint8_t get(const uint8_t* m, size_t i) {
	return (m[i / 2] >> ((i % 2) * 4)) & 0xF;
}

static void set(uint8_t* m, size_t i, uint8_t v) {
	m[i / 2] = (uint8_t)((m[i / 2] & ~(0x0F << ((i % 2) * 4))) | (v << ((i % 2) * 4)));
}

static void clear(void) {
	memset(ids, 0, sizeof(ids));
	memset(meta, 0, sizeof(meta));
	memset(out, 0, sizeof(out));
}

/* stone is opaque, everything else (air, chests) is not */
static bool opaque(uint8_t id) {
	return id == 1;
}

/* save, then load what was saved: back where it started */
static void roundtrip(void) {
	uint32_t* hinges = NULL;
	size_t n = 0;
	block_format_save(ids, meta, out, &hinges, &n);
	uint8_t back[BF_BLOCKS / 2];
	memcpy(back, out, sizeof(back));
	block_format_load(BF_CAVEX_B173, ids, back, opaque, hinges, n);
	CHECK(!memcmp(back, meta, sizeof(back)), "round trip changed metadata");
	free(hinges);
}

static void test_detect(void) {
	CHECK(block_format_detect(true, 0) == BF_CAVEX_B173, "marker");
	CHECK(block_format_detect(true, 1234) == BF_CAVEX_B173, "marker + time");
	CHECK(block_format_detect(false, 0) == BF_CAVEX_OLD, "old CavEX");
	CHECK(block_format_detect(false, 5000) == BF_B173, "Minecraft");
}

static void test_piston(void) {
	/* internal (enum side) -> b1.7.3 */
	static const uint8_t to_b[6] = {1, 0, 4, 5, 2, 3};
	for(uint8_t f = 0; f < 6; f++) {
		for(int ext = 0; ext < 2; ext++) {
			clear();
			size_t i = IDX(3, 40, 5);
			ids[i] = 33;
			set(meta, i, (uint8_t)(f | (ext ? 8 : 0)));
			size_t h = IDX(4, 40, 5);
			ids[h] = 34; /* head, sticky */
			set(meta, h, (uint8_t)(f | 8));
			uint32_t* hinges = NULL;
			size_t n = 0;
			block_format_save(ids, meta, out, &hinges, &n);
			free(hinges);
			CHECK(get(out, i) == (to_b[f] | (ext ? 8 : 0)), "piston %d ext %d: %d", f,
				  ext, get(out, i));
			CHECK(get(out, h) == (to_b[f] | 8), "head %d: %d", f, get(out, h));
			roundtrip();
		}
	}
	/* sticky piston too */
	clear();
	ids[IDX(0, 1, 0)] = 29;
	set(meta, IDX(0, 1, 0), 2);
	uint32_t* hinges = NULL;
	size_t n = 0;
	block_format_save(ids, meta, out, &hinges, &n);
	free(hinges);
	CHECK(get(out, IDX(0, 1, 0)) == 4, "sticky piston -X");
}

static void test_bed(void) {
	static const uint8_t to_b[4] = {0, 3, 2, 1};
	for(uint8_t d = 0; d < 4; d++) {
		clear();
		size_t foot = IDX(8, 64, 8), head = IDX(9, 64, 8);
		ids[foot] = ids[head] = 26;
		set(meta, foot, d);
		set(meta, head, (uint8_t)(d | 8));
		uint32_t* hinges = NULL;
		size_t n = 0;
		block_format_save(ids, meta, out, &hinges, &n);
		free(hinges);
		CHECK(get(out, foot) == to_b[d] && get(out, head) == (to_b[d] | 8),
			  "bed %d: %d %d", d, get(out, foot), get(out, head));
		roundtrip();
	}
}

/* a door: bottom at y, top at y + 1 */
static void door(uint8_t bottom, uint8_t top) {
	clear();
	ids[IDX(2, 70, 2)] = ids[IDX(2, 71, 2)] = 64;
	set(meta, IDX(2, 70, 2), bottom);
	set(meta, IDX(2, 71, 2), top);
}

static void test_door(void) {
	for(uint8_t v = 0; v < 4; v++) {
		uint8_t sr = (uint8_t)((v + 1) & 3), sl = (uint8_t)((v + 3) & 3);
		/* internal (bottom, top) and the expected b1.7.3 bottom */
		struct {
			uint8_t bottom, top, b, left;
		} cases[4] = {
			{v, (uint8_t)(v | 8), v, 0},                                /* right, closed */
			{(uint8_t)(4 | sr), (uint8_t)(sr | 8), (uint8_t)(4 | v), 0}, /* right, open */
			{v, (uint8_t)(v | 4 | 8), (uint8_t)(4 | ((v + 3) & 3)), 1}, /* left, closed */
			{(uint8_t)(4 | sl), (uint8_t)(sl | 4 | 8), sl, 1},           /* left, open */
		};
		for(int c = 0; c < 4; c++) {
			door(cases[c].bottom, cases[c].top);
			uint32_t* hinges = NULL;
			size_t n = 0;
			block_format_save(ids, meta, out, &hinges, &n);
			CHECK(get(out, IDX(2, 70, 2)) == cases[c].b
					  && get(out, IDX(2, 71, 2)) == (cases[c].b | 8),
				  "door %d case %d: %d %d, expected %d", v, c,
				  get(out, IDX(2, 70, 2)), get(out, IDX(2, 71, 2)), cases[c].b);
			CHECK(n == cases[c].left
					  && (!n || hinges[0] == IDX(2, 70, 2)),
				  "door %d case %d: %zu left hinges", v, c, n);
			free(hinges);
			roundtrip();
		}
	}
	/* a Minecraft door: closed d stays d, open 4|d becomes CavEX's swing */
	door(0, 0);
	set(meta, IDX(2, 70, 2), 4 | 2);
	set(meta, IDX(2, 71, 2), 4 | 2 | 8);
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(get(meta, IDX(2, 70, 2)) == (4 | 3) && get(meta, IDX(2, 71, 2)) == (3 | 8),
		  "Minecraft open door: %d %d", get(meta, IDX(2, 70, 2)),
		  get(meta, IDX(2, 71, 2)));
}

static void test_old_cavex_untouched(void) {
	clear();
	ids[IDX(1, 2, 3)] = 26;
	set(meta, IDX(1, 2, 3), 1);
	ids[IDX(5, 2, 3)] = 33;
	set(meta, IDX(5, 2, 3), 2);
	ids[IDX(7, 2, 3)] = 54;
	uint8_t before[sizeof(meta)];
	memcpy(before, meta, sizeof(meta));
	block_format_load(BF_CAVEX_OLD, ids, meta, opaque, NULL, 0);
	CHECK(!memcmp(before, meta, sizeof(meta)), "old CavEX chunk changed");
}

static uint8_t chest_meta(int x, int y, int z) {
	return get(meta, IDX(x, y, z));
}

static void test_chest_b173(void) {
	/* a single chest faces +Z (CavEX 2) */
	clear();
	ids[IDX(5, 60, 5)] = 54;
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(chest_meta(5, 60, 5) == 2, "single chest: %d", chest_meta(5, 60, 5));

	/* stone in front (+Z): it faces -Z (0) */
	clear();
	ids[IDX(5, 60, 5)] = 54;
	ids[IDX(5, 60, 6)] = 1;
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(chest_meta(5, 60, 5) == 0, "blocked at +Z: %d", chest_meta(5, 60, 5));

	/* stone at +X only: faces -X (3) */
	clear();
	ids[IDX(5, 60, 5)] = 54;
	ids[IDX(6, 60, 5)] = 1;
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(chest_meta(5, 60, 5) == 3, "blocked at +X: %d", chest_meta(5, 60, 5));

	/* two chests along X face +Z: anchor (left, 4) at -X, right half (8)
	 * at anchor + (1, 0) */
	clear();
	ids[IDX(5, 60, 5)] = ids[IDX(6, 60, 5)] = 54;
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(chest_meta(5, 60, 5) == (2 | 4) && chest_meta(6, 60, 5) == (2 | 8),
		  "double along X: %d %d", chest_meta(5, 60, 5), chest_meta(6, 60, 5));

	/* along Z, blocked at -X: face +X (1), right half at anchor + (0, -1) */
	clear();
	ids[IDX(5, 60, 5)] = ids[IDX(5, 60, 6)] = 54;
	ids[IDX(4, 60, 5)] = 1;
	block_format_load(BF_B173, ids, meta, opaque, NULL, 0);
	CHECK(chest_meta(5, 60, 6) == (1 | 4) && chest_meta(5, 60, 5) == (1 | 8),
		  "double along Z: %d %d", chest_meta(5, 60, 6), chest_meta(5, 60, 5));

	/* CavEX's chest bits survive a save and load of its own */
	clear();
	ids[IDX(5, 60, 5)] = 54;
	set(meta, IDX(5, 60, 5), 1 | 4);
	roundtrip();
}

static void test_others_untouched(void) {
	clear();
	ids[IDX(0, 10, 0)] = 50; /* torch, same encoding */
	set(meta, IDX(0, 10, 0), 3);
	ids[IDX(0, 11, 0)] = 53; /* stairs, upside down */
	set(meta, IDX(0, 11, 0), 4 | 1);
	uint32_t* hinges = NULL;
	size_t n = 0;
	block_format_save(ids, meta, out, &hinges, &n);
	free(hinges);
	CHECK(get(out, IDX(0, 10, 0)) == 3 && get(out, IDX(0, 11, 0)) == 5,
		  "other blocks changed");
}

int main(void) {
	test_detect();
	test_piston();
	test_bed();
	test_door();
	test_old_cavex_untouched();
	test_chest_b173();
	test_others_untouched();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#else
/* avoid an empty translation unit in the game build */
typedef int test_block_format_unused;
#endif /* BLOCK_FORMAT_TESTING */
