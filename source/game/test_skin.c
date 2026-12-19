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

/* Tests of player skins: PNG validation, skin files, recipes. */

/* built only as the test_skin program (the Wii build takes every .c file
 * of this directory) */
#ifdef SKIN_TESTING

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../lodepng/lodepng.h"
#include "skin.h"
#include "skin_builder.h"
#include "../miikit/mii.h"
#include "mii_parts.h"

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

#define TEST_DIR "test_skin_tmp/skins"

/* lodepng's allocators (the test build has LODEPNG_NO_COMPILE_ALLOCATORS):
 * they record the largest single request */
static size_t largest_alloc = 0;
void* lodepng_malloc(size_t size) {
	if(size > largest_alloc)
		largest_alloc = size;
	return malloc(size);
}
void* lodepng_realloc(void* ptr, size_t size) {
	if(size > largest_alloc)
		largest_alloc = size;
	return realloc(ptr, size);
}
void lodepng_free(void* ptr) {
	free(ptr);
}

static uint8_t pattern[SKIN_W * SKIN_H * 4];

static void make_pattern(void) {
	for(int k = 0; k < SKIN_W * SKIN_H; k++) {
		pattern[k * 4 + 0] = (uint8_t)(k * 7);
		pattern[k * 4 + 1] = (uint8_t)(k * 13);
		pattern[k * 4 + 2] = (uint8_t)(k / 8);
		pattern[k * 4 + 3] = (k % 5) ? 255 : 0;
	}
	/* fully transparent pixels: only alpha matters */
	for(int k = 0; k < SKIN_W * SKIN_H; k++)
		if(!pattern[k * 4 + 3])
			pattern[k * 4 + 0] = pattern[k * 4 + 1] = pattern[k * 4 + 2] = 0;
}

static void test_decode_roundtrip(void) {
	uint8_t* png;
	size_t len;
	CHECK(skin_encode(pattern, &png, &len), "encode failed");
	CHECK(len > 0 && len <= SKIN_PNG_MAX, "len %zu", len);
	uint8_t* rgba = skin_decode(png, len);
	CHECK(rgba != NULL, "decode failed");
	if(rgba)
		CHECK(!memcmp(rgba, pattern, sizeof(pattern)), "pixels differ");
	free(rgba);
	free(png);
}

static void test_decode_rejects(void) {
	uint8_t small[32 * 32 * 4];
	memset(small, 200, sizeof(small));
	unsigned char* png;
	size_t len;
	lodepng_encode32(&png, &len, small, 32, 32);
	CHECK(skin_decode(png, len) == NULL, "32x32 accepted");
	free(png);

	uint8_t junk[500];
	for(size_t k = 0; k < sizeof(junk); k++)
		junk[k] = (uint8_t)(k * 31);
	CHECK(skin_decode(junk, sizeof(junk)) == NULL, "junk accepted");

	/* a valid PNG, but claimed to be larger than allowed */
	uint8_t* ok;
	skin_encode(pattern, &ok, &len);
	uint8_t* big = calloc(1, SKIN_PNG_MAX + 1);
	memcpy(big, ok, len);
	CHECK(skin_decode(big, SKIN_PNG_MAX + 1) == NULL, "oversize accepted");
	free(big);
	free(ok);
	CHECK(skin_decode(NULL, 0) == NULL, "NULL accepted");
}

/* A tiny PNG that claims to be huge must be refused before lodepng
 * reserves memory for the claimed size (a remote client could send it). */
static void test_decode_size_bomb(void) {
	uint8_t px[4 * 4 * 4] = {0};
	unsigned char* png;
	size_t len;
	lodepng_encode32(&png, &len, px, 4, 4);
	/* IHDR: width at byte 16, height at byte 20 (big endian), then fix the
	 * chunk CRC so the header itself is valid */
	unsigned w = 2500, h = 2500;
	png[16] = w >> 24; png[17] = w >> 16; png[18] = w >> 8; png[19] = w;
	png[20] = h >> 24; png[21] = h >> 16; png[22] = h >> 8; png[23] = h;
	lodepng_chunk_generate_crc(png + 8);
	largest_alloc = 0;
	CHECK(skin_decode(png, len) == NULL, "size bomb accepted");
	CHECK(largest_alloc < 64 * 1024, "size bomb allocated %zu bytes",
		  largest_alloc);
	free(png);
}

static struct skin_recipe sample_recipe(void) {
	struct skin_recipe r;
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		r.part[c] = (uint8_t)(c + 1);
		r.color[c] = (uint8_t)(c * 2);
	}
	return r;
}

static void test_save_load(void) {
	struct skin_recipe r = sample_recipe();
	CHECK(skin_save("abc", pattern, &r, NULL), "save failed");
	uint8_t png[SKIN_PNG_MAX];
	size_t len = 0;
	CHECK(skin_load_png("abc", png, &len), "load png failed");
	uint8_t* rgba = skin_decode(png, len);
	CHECK(rgba && !memcmp(rgba, pattern, sizeof(pattern)), "saved pixels");
	free(rgba);
	struct skin_recipe back;
	memset(&back, 0xEE, sizeof(back));
	CHECK(skin_load_recipe("abc", &back), "load recipe failed");
	CHECK(!memcmp(&back, &r, sizeof(r)), "recipe differs");
}

/* revision of the lobby's copy and "edited here since" */
static void test_sync_state(void) {
	skin_delete("abc");
	uint32_t rev = 99;
	bool dirty = false;
	CHECK(!skin_sync_state("abc", &rev, &dirty), "state without a skin");

	struct skin_recipe r = sample_recipe();
	skin_save("abc", pattern, &r, NULL);
	CHECK(skin_sync_state("abc", &rev, &dirty) && rev == 0 && dirty,
		  "new skin: rev %u dirty %d", rev, dirty);

	CHECK(skin_mark_synced("abc", 5), "mark synced");
	CHECK(skin_sync_state("abc", &rev, &dirty) && rev == 5 && !dirty,
		  "synced: rev %u dirty %d", rev, dirty);
	struct skin_recipe back;
	CHECK(skin_load_recipe("abc", &back) && !memcmp(&back, &r, sizeof(r)),
		  "recipe kept when marked synced");

	/* an edit keeps the revision it is based on */
	r.part[SKIN_CAT_HAIR] = 2;
	skin_save("abc", pattern, &r, NULL);
	CHECK(skin_sync_state("abc", &rev, &dirty) && rev == 5 && dirty,
		  "edited: rev %u dirty %d", rev, dirty);
	CHECK(!skin_mark_synced("nothere", 1), "marked a missing skin");
}

/* a skin from the lobby is written as it came */
static void test_store(void) {
	uint8_t* png;
	size_t len;
	CHECK(skin_encode(pattern, &png, &len), "encode");
	struct skin_recipe r = sample_recipe();
	CHECK(skin_store("xyz", png, len, &r, NULL, 7), "store");
	uint8_t back[SKIN_PNG_MAX];
	size_t back_len = 0;
	CHECK(skin_load_png("xyz", back, &back_len) && back_len == len
			  && !memcmp(back, png, len),
		  "stored bytes");
	uint32_t rev = 0;
	bool dirty = true;
	CHECK(skin_sync_state("xyz", &rev, &dirty) && rev == 7 && !dirty,
		  "stored: rev %u dirty %d", rev, dirty);
	struct skin_recipe rr;
	CHECK(skin_load_recipe("xyz", &rr) && !memcmp(&rr, &r, sizeof(r)),
		  "stored recipe");
	/* garbage is not stored */
	png[1] ^= 0xFF;
	CHECK(!skin_store("bad", png, len, &r, NULL, 1), "bad png stored");
	CHECK(!skin_load_png("bad", back, &back_len), "bad png on disk");
	free(png);
	skin_delete("xyz");
}

/* the Mii chosen for a skin is kept with it */
static void test_mii_file(void) {
	struct skin_recipe r = sample_recipe();
	uint8_t mii[SKIN_MII_LEN], back[SKIN_MII_LEN];
	for(int i = 0; i < SKIN_MII_LEN; i++)
		mii[i] = (uint8_t)(i * 7 + 1);
	CHECK(skin_save("abc", pattern, &r, mii), "save with a Mii");
	memset(back, 0, sizeof(back));
	CHECK(skin_load_mii("abc", back) && !memcmp(back, mii, sizeof(mii)),
		  "Mii read back");
	/* marking it synced keeps it */
	skin_mark_synced("abc", 3);
	memset(back, 0, sizeof(back));
	CHECK(skin_load_mii("abc", back) && !memcmp(back, mii, sizeof(mii)),
		  "Mii kept when synced");
	/* saved without one: gone */
	CHECK(skin_save("abc", pattern, &r, NULL), "save without a Mii");
	CHECK(!skin_load_mii("abc", back), "Mii still there");

	uint8_t* png;
	size_t len;
	skin_encode(pattern, &png, &len);
	CHECK(skin_store("xyz", png, len, &r, mii, 4), "store with a Mii");
	memset(back, 0, sizeof(back));
	CHECK(skin_load_mii("xyz", back) && !memcmp(back, mii, sizeof(mii)),
		  "stored Mii");
	free(png);
	skin_delete("xyz");
	/* all zero counts as none */
	memset(mii, 0, sizeof(mii));
	skin_save("abc", pattern, &r, mii);
	CHECK(!skin_load_mii("abc", back), "an empty Mii is no Mii");
}

/* the finished Mii (mii_parts) is kept beside the skin */
static void test_parts_file(void) {
	struct skin_recipe r = sample_recipe();
	uint8_t mii[SKIN_MII_LEN];
	for(int i = 0; i < SKIN_MII_LEN; i++)
		mii[i] = (uint8_t)(i + 1);
	uint8_t blob[300];
	for(size_t i = 0; i < sizeof(blob); i++)
		blob[i] = (uint8_t)(i * 3);
	skin_save("abc", pattern, &r, mii);
	CHECK(skin_save_parts("abc", blob, sizeof(blob)), "save parts");
	uint8_t* back = NULL;
	size_t len = 0;
	CHECK(skin_load_parts("abc", &back, &len) && len == sizeof(blob)
			  && !memcmp(back, blob, len),
		  "parts read back");
	free(back);
	/* saved without a Mii: the parts are gone too */
	skin_save("abc", pattern, &r, NULL);
	CHECK(!skin_load_parts("abc", &back, &len), "parts kept without a Mii");
	skin_save("abc", pattern, &r, mii);
	skin_save_parts("abc", blob, sizeof(blob));
	skin_delete("abc");
	CHECK(!skin_load_parts("abc", &back, &len), "parts kept after delete");
	CHECK(!skin_save_parts("../x", blob, sizeof(blob)), "bad id");
}

static void test_bad_json(void) {
	struct skin_recipe r = sample_recipe();
	skin_save("abc", pattern, &r, NULL);
	FILE* f = fopen(TEST_DIR "/abc.json", "w");
	fputs("garbage", f);
	fclose(f);
	struct skin_recipe back;
	memset(&back, 0x11, sizeof(back));
	CHECK(!skin_load_recipe("abc", &back), "garbage json accepted");
	CHECK(back.part[0] == 0x11, "recipe touched on failure");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(skin_load_png("abc", png, &len), "png lost with bad json");
}

static void test_delete(void) {
	struct skin_recipe r = sample_recipe();
	skin_save("abc", pattern, &r, NULL);
	skin_delete("abc");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(!skin_load_png("abc", png, &len), "png still there");
	CHECK(!skin_load_recipe("abc", &r), "json still there");
}

static void test_path_safety(void) {
	struct skin_recipe r = sample_recipe();
	CHECK(!skin_save("../x", pattern, &r, NULL), "../x accepted");
	CHECK(!skin_save("", pattern, &r, NULL), "empty id accepted");
	CHECK(!skin_save("a/b", pattern, &r, NULL), "a/b accepted");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(!skin_load_png("../x", png, &len), "load ../x accepted");
}

/* opaque area of the classic 64x32 layout (head, body, arms, legs) */
static bool in_body(int x, int y) {
	if(y < 8)
		return x >= 8 && x < 24;
	if(y < 16)
		return x < 32;
	if(y < 20)
		return (x >= 4 && x < 12) || (x >= 20 && x < 36) || (x >= 44 && x < 52);
	return x < 56;
}

#define PARTS_DIR "../assets/skin_parts.png"

static void test_parts_load(void) {
	/* all templates in one file */
	int n = skin_parts_load(PARTS_DIR);
	CHECK(n == 31, "%d parts found", n);
	static const int expect[SKIN_CAT_COUNT] = {
		[SKIN_CAT_SKIN] = 1, [SKIN_CAT_FACE] = 4,	  [SKIN_CAT_EYES] = 3,
		[SKIN_CAT_HAIR] = 7, [SKIN_CAT_TOP] = 5,	  [SKIN_CAT_TROUSERS] = 4,
		[SKIN_CAT_SHOES] = 3, [SKIN_CAT_BEARD] = 4, [SKIN_CAT_GLASSES] = 3,
	};
	for(int c = 0; c < SKIN_CAT_COUNT; c++)
		CHECK(skin_parts_count(c) == expect[c], "category %d: %d options", c,
			  skin_parts_count(c));
	CHECK(skin_palette_count(SKIN_CAT_TOP) > 0, "top has no palette");
	CHECK(skin_palette_count(SKIN_CAT_FACE) == 0, "face has a palette");
	CHECK(skin_cat_name(SKIN_CAT_HAIR) && *skin_cat_name(SKIN_CAT_HAIR),
		  "no name");
	skin_parts_free();
}

static void test_compose_default(void) {
	skin_parts_load(PARTS_DIR);
	struct skin_recipe r;
	skin_recipe_default(&r);
	static uint8_t rgba[SKIN_W * SKIN_H * 4];
	skin_compose(&r, rgba);
	bool opaque = true;
	for(int y = 0; y < SKIN_H; y++)
		for(int x = 0; x < SKIN_W; x++)
			if(in_body(x, y) && rgba[(x + y * SKIN_W) * 4 + 3] != 255)
				opaque = false;
	CHECK(opaque, "body not opaque");
	/* the cheeks (head front, row 14) show the skin tone, not grey */
	const uint8_t* c = rgba + (9 + 14 * SKIN_W) * 4;
	CHECK(!(c[0] == c[1] && c[1] == c[2]), "cheek is grey %d %d %d", c[0],
		  c[1], c[2]);
	/* different tops give different pixels on the chest */
	static uint8_t other[SKIN_W * SKIN_H * 4];
	r.color[SKIN_CAT_TOP] = (uint8_t)(r.color[SKIN_CAT_TOP] + 1);
	skin_compose(&r, other);
	CHECK(memcmp(rgba + (22 + 24 * SKIN_W) * 4, other + (22 + 24 * SKIN_W) * 4,
				 3),
		  "top colour has no effect");
	skin_parts_free();
}

static void test_compose_deterministic(void) {
	skin_parts_load(PARTS_DIR);
	struct skin_recipe a, b;
	skin_recipe_random(&a, 1234);
	skin_recipe_random(&b, 1234);
	CHECK(!memcmp(&a, &b, sizeof(a)), "random not deterministic");
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		CHECK(a.part[c] < skin_parts_count(c), "part out of range");
		CHECK(skin_palette_count(c) == 0 || a.color[c] < skin_palette_count(c),
			  "colour out of range");
	}
	static uint8_t x[SKIN_W * SKIN_H * 4], y[SKIN_W * SKIN_H * 4];
	skin_compose(&a, x);
	skin_compose(&b, y);
	CHECK(!memcmp(x, y, sizeof(x)), "compose not deterministic");
	skin_parts_free();
}

static void test_palette_color(void) {
	uint8_t rgb[3];
	CHECK(skin_palette_color(SKIN_CAT_TOP, 0, rgb), "top colour 0");
	CHECK(!skin_palette_color(SKIN_CAT_TOP, skin_palette_count(SKIN_CAT_TOP),
							  rgb),
		  "colour past the end");
	CHECK(!skin_palette_color(SKIN_CAT_FACE, 0, rgb), "face has a colour");
}

#define ATLAS_FILE "test_skin_tmp/atlas.png"
#define SLOT (SKIN_W * SKIN_H * 4)

/* an atlas: skin (1 part), empty separator, face (2 parts), then it ends */
static void write_small_atlas(int width) {
	static uint8_t img[SLOT * 4];
	memset(img, 0, sizeof(img));
	for(int k = 0; k < SKIN_W * SKIN_H; k++) {
		img[k * 4 + 0] = 200; /* skin: red everywhere */
		img[k * 4 + 3] = 255;
	}
	/* face 0: one green pixel, face 1: one blue pixel (head front) */
	uint8_t* f0 = img + 2 * SLOT + (9 + 10 * SKIN_W) * 4;
	f0[1] = 255;
	f0[3] = 255;
	uint8_t* f1 = img + 3 * SLOT + (9 + 10 * SKIN_W) * 4;
	f1[2] = 255;
	f1[3] = 255;
	lodepng_encode32_file(ATLAS_FILE, img, width, SKIN_H * 4);
}

static void test_atlas_layout(void) {
	write_small_atlas(SKIN_W);
	int n = skin_parts_load(ATLAS_FILE);
	CHECK(n == 3, "%d parts in the small atlas", n);
	CHECK(skin_parts_count(SKIN_CAT_SKIN) == 1, "skin count");
	CHECK(skin_parts_count(SKIN_CAT_FACE) == 2, "face count %d",
		  skin_parts_count(SKIN_CAT_FACE));
	CHECK(skin_parts_count(SKIN_CAT_EYES) == 1, "missing eyes not a fallback");
	CHECK(skin_parts_count(SKIN_CAT_HAIR) == 1, "missing hair not 'none'");

	struct skin_recipe r;
	memset(&r, 0, sizeof(r));
	r.part[SKIN_CAT_FACE] = 1;
	static uint8_t rgba[SLOT];
	skin_compose(&r, rgba);
	const uint8_t* p = rgba + (9 + 10 * SKIN_W) * 4;
	CHECK(p[2] == 255 && p[1] == 0, "face 1 not composed: %d %d %d", p[0],
		  p[1], p[2]);
	skin_parts_free();

	/* not 64 pixels wide: no templates */
	write_small_atlas(SKIN_W * 2);
	CHECK(skin_parts_load(ATLAS_FILE) == 0, "wrong width accepted");
	skin_parts_free();
	remove(ATLAS_FILE);
}

/* a Mii gives the skin builder's choices for its fallback skin */
static void test_recipe_from_mii(void) {
	mii m;
	mii_default(&m, MII_MALE);
	m.fav_color = MII_RED;
	m.face_color = 5; /* the darkest skin */
	m.hair_color = 0; /* black */
	m.beard_type = 0;
	m.mustache = 0;
	m.glass_type = 0;
	uint8_t raw[MII_SIZE];
	mii_pack(&m, raw);
	struct skin_recipe r;
	skin_recipe_from_mii(raw, &r);
	uint8_t rgb[3];
	skin_palette_color(SKIN_CAT_TOP, r.color[SKIN_CAT_TOP], rgb);
	CHECK(rgb[0] > 150 && rgb[1] < 100 && rgb[2] < 100,
		  "red favourite: top %d %d %d", rgb[0], rgb[1], rgb[2]);
	skin_palette_color(SKIN_CAT_SKIN, r.color[SKIN_CAT_SKIN], rgb);
	CHECK(rgb[0] < 120, "dark skin: %d %d %d", rgb[0], rgb[1], rgb[2]);
	CHECK(r.color[SKIN_CAT_HAIR] == 0, "black hair: %d",
		  r.color[SKIN_CAT_HAIR]);
	CHECK(r.part[SKIN_CAT_HAIR] == 1, "short hair for a man");
	CHECK(r.part[SKIN_CAT_BEARD] == 0 && r.part[SKIN_CAT_GLASSES] == 0,
		  "no beard, no glasses");

	mii_default(&m, MII_FEMALE);
	m.fav_color = MII_WHITE;
	m.face_color = 0;
	m.glass_type = 3;
	mii_pack(&m, raw);
	skin_recipe_from_mii(raw, &r);
	skin_palette_color(SKIN_CAT_TOP, r.color[SKIN_CAT_TOP], rgb);
	CHECK(rgb[0] > 200 && rgb[1] > 200 && rgb[2] > 200,
		  "white favourite: top %d %d %d", rgb[0], rgb[1], rgb[2]);
	skin_palette_color(SKIN_CAT_SKIN, r.color[SKIN_CAT_SKIN], rgb);
	CHECK(rgb[0] > 230, "light skin: %d %d %d", rgb[0], rgb[1], rgb[2]);
	CHECK(r.part[SKIN_CAT_HAIR] == 2, "long hair for a woman");
	CHECK(r.part[SKIN_CAT_GLASSES] == 1, "glasses");

	mii_default(&m, MII_MALE);
	m.beard_type = 2;
	m.beard_color = 7; /* blond */
	m.hair_color = 7;
	mii_pack(&m, raw);
	skin_recipe_from_mii(raw, &r);
	CHECK(r.part[SKIN_CAT_BEARD] == 2, "beard");
	CHECK(r.color[SKIN_CAT_BEARD] == r.color[SKIN_CAT_HAIR],
		  "blond beard like the hair");
	m.beard_type = 0;
	m.mustache = 1;
	mii_pack(&m, raw);
	skin_recipe_from_mii(raw, &r);
	CHECK(r.part[SKIN_CAT_BEARD] == 3, "moustache");
}

/* only Miis the Wii itself would accept are passed on */
static void test_mii_valid(void) {
	uint8_t raw[MII_SIZE];
	memset(raw, 0, sizeof(raw));
	CHECK(!skin_mii_valid(raw), "all zero is no Mii");
	mii m;
	mii_default(&m, MII_MALE);
	m.id[0] = 0x80;
	m.id[7] = 1;
	mii_pack(&m, raw);
	CHECK(skin_mii_valid(raw), "a plain Mii");
	m.brow_y = 0; /* below the Wii's limit of 3 */
	mii_pack(&m, raw);
	CHECK(!skin_mii_valid(raw), "a Mii the Wii refuses");
	CHECK(!skin_mii_valid(NULL), "NULL");
}

/* ---- the finished Mii a Wii sends (mii_parts) ---- */

static int16_t mp_pos[3 * 4] = {0, 0, 0, 100, 0, 0, 0, 100, 0, 0, 0, 100};
static int8_t mp_nrm[3 * 4] = {0, 0, 64, 0, 0, 64, 0, 0, 64, 0, 0, 64};
static int16_t mp_st[2 * 4] = {0, 0, 256, 0, 0, 256, 256, 256};
static uint16_t mp_idx[6] = {0, 1, 2, 1, 3, 2};
static uint8_t mp_tex[8 * 4 * 2];

static void sample_parts(struct mii_parts* p) {
	memset(p, 0, sizeof(*p));
	p->body_scale[0] = 1.5F;
	p->head_y = 42.0F;
	p->shoulder[0] = -7.25F;
	p->arm_len = 20.0F;
	for(size_t i = 0; i < sizeof(mp_tex); i++)
		mp_tex[i] = (uint8_t)(i * 13);
	p->tex[MII_PARTS_TEX_MASK] = (struct mii_parts_tex) {8, 4, 0, 1, mp_tex};
	struct mii_parts_mesh* m = &p->part[3];
	m->nverts = 4;
	m->pos_frac = 6;
	m->st_frac = 8;
	m->color = 0x11223344;
	m->tex = MII_PARTS_TEX_MASK;
	m->flip = 1;
	m->pos = mp_pos;
	m->nrm = mp_nrm;
	m->st = mp_st;
	m->corners = 6;
	m->idx = mp_idx;
}

static void test_mii_parts_roundtrip(void) {
	struct mii_parts in, out;
	sample_parts(&in);
	uint8_t* blob;
	size_t len;
	CHECK(mii_parts_write(&in, &blob, &len), "write");
	CHECK(mii_parts_parse(blob, len, &out), "parse");
	CHECK(out.body_scale[0] == 1.5F && out.head_y == 42.0F
			  && out.shoulder[0] == -7.25F && out.arm_len == 20.0F,
		  "scalars");
	const struct mii_parts_tex* t = &out.tex[MII_PARTS_TEX_MASK];
	CHECK(t->w == 8 && t->h == 4 && t->wrap_t == 1
			  && !memcmp(t->rgb5a3, mp_tex, sizeof(mp_tex)),
		  "texture");
	CHECK(out.tex[MII_PARTS_TEX_FACE].w == 0, "missing texture stays missing");
	const struct mii_parts_mesh* m = &out.part[3];
	CHECK(m->nverts == 4 && m->pos_frac == 6 && m->st_frac == 8
			  && m->color == 0x11223344 && m->tex == MII_PARTS_TEX_MASK
			  && m->flip == 1,
		  "mesh header");
	CHECK(!memcmp(m->pos, mp_pos, sizeof(mp_pos))
			  && !memcmp(m->nrm, mp_nrm, sizeof(mp_nrm))
			  && !memcmp(m->st, mp_st, sizeof(mp_st)) && m->corners == 6
			  && !memcmp(m->idx, mp_idx, sizeof(mp_idx)),
		  "mesh data");
	CHECK(out.part[0].nverts == 0 && out.part[15].nverts == 0, "empty parts");
	mii_parts_free(&out);

	/* every cut short is refused */
	bool all_refused = true;
	for(size_t n = 0; n < len; n++) {
		if(mii_parts_parse(blob, n, &out)) {
			all_refused = false;
			mii_parts_free(&out);
		}
	}
	CHECK(all_refused, "a truncated blob was accepted");
	blob[0] ^= 1;
	CHECK(!mii_parts_parse(blob, len, &out), "bad magic accepted");
	free(blob);
	CHECK(!mii_parts_parse(NULL, 0, &out), "NULL accepted");
}

static void test_mii_parts_rejects(void) {
	struct mii_parts in, out;
	uint8_t* blob;
	size_t len;

	sample_parts(&in);
	uint16_t bad_idx[6] = {0, 1, 2, 1, 3, 4}; /* 4 >= nverts */
	in.part[3].idx = bad_idx;
	CHECK(mii_parts_write(&in, &blob, &len), "write bad index");
	CHECK(!mii_parts_parse(blob, len, &out), "index out of range accepted");
	free(blob);

	sample_parts(&in);
	in.part[3].corners = 5; /* not whole triangles */
	CHECK(mii_parts_write(&in, &blob, &len), "write 5 corners");
	CHECK(!mii_parts_parse(blob, len, &out), "5 corners accepted");
	free(blob);

	sample_parts(&in);
	in.part[3].tex = 9; /* no such texture */
	CHECK(mii_parts_write(&in, &blob, &len), "write bad texture");
	CHECK(!mii_parts_parse(blob, len, &out), "texture 9 accepted");
	free(blob);

	sample_parts(&in);
	static uint8_t big[2048 * 4 * 2];
	in.tex[MII_PARTS_TEX_MASK] = (struct mii_parts_tex) {2048, 4, 0, 0, big};
	CHECK(mii_parts_write(&in, &blob, &len), "write a huge texture");
	CHECK(!mii_parts_parse(blob, len, &out), "width 2048 accepted");
	free(blob);
}

/* RGB5A3 tiles back to RGBA */
static void test_mii_parts_rgba(void) {
	/* one 4x4 tile: texel 0 opaque red, texel 1 half-transparent blue,
	 * texel 5 (x 1, y 1) opaque white */
	uint8_t tiles[4 * 4 * 2];
	memset(tiles, 0, sizeof(tiles));
	tiles[0] = 0xFC; /* 1 11111 00000 00000 */
	tiles[1] = 0x00;
	tiles[2] = 0x40; /* 0 100 0000 0000 1111: alpha 4/7 */
	tiles[3] = 0x0F;
	tiles[10] = 0xFF;
	tiles[11] = 0xFF;
	struct mii_parts_tex t = {4, 4, 0, 0, tiles};
	uint8_t rgba[4 * 4 * 4];
	mii_parts_rgba(&t, rgba);
	CHECK(rgba[0] == 255 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 255,
		  "red %d %d %d %d", rgba[0], rgba[1], rgba[2], rgba[3]);
	CHECK(rgba[4] == 0 && rgba[5] == 0 && rgba[6] == 255 && rgba[7] > 130
			  && rgba[7] < 160,
		  "blue %d %d %d %d", rgba[4], rgba[5], rgba[6], rgba[7]);
	const uint8_t* w = rgba + (1 + 1 * 4) * 4;
	CHECK(w[0] == 255 && w[1] == 255 && w[2] == 255 && w[3] == 255, "white");
}

static void test_parts_missing(void) {
	CHECK(skin_parts_load("does_not_exist") == 0, "found parts");
	struct skin_recipe r;
	skin_recipe_default(&r);
	static uint8_t rgba[SKIN_W * SKIN_H * 4];
	skin_compose(&r, rgba);
	bool opaque = true;
	for(int y = 0; y < SKIN_H; y++)
		for(int x = 0; x < SKIN_W; x++)
			if(in_body(x, y) && rgba[(x + y * SKIN_W) * 4 + 3] != 255)
				opaque = false;
	CHECK(opaque, "fallback body not opaque");
	/* an out-of-range recipe does not crash either */
	memset(&r, 200, sizeof(r));
	skin_compose(&r, rgba);
	skin_parts_free();
}

int main(void) {
	mkdir("test_skin_tmp", 0755);
	skin_set_dir(TEST_DIR); /* does not exist yet: skin_save creates it */
	make_pattern();

	test_decode_roundtrip();
	test_decode_rejects();
	test_decode_size_bomb();
	test_save_load();
	test_sync_state();
	test_store();
	test_mii_file();
	test_parts_file();
	test_bad_json();
	test_delete();
	test_path_safety();
	test_parts_load();
	test_compose_default();
	test_compose_deterministic();
	test_parts_missing();
	test_atlas_layout();
	test_recipe_from_mii();
	test_mii_valid();
	test_mii_parts_roundtrip();
	test_mii_parts_rejects();
	test_mii_parts_rgba();
	test_palette_color();

	remove(TEST_DIR "/abc.png");
	remove(TEST_DIR "/abc.json");
	rmdir(TEST_DIR);
	rmdir("test_skin_tmp");
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#else
/* avoid an empty translation unit in the game build */
typedef int test_skin_unused;
#endif /* SKIN_TESTING */
