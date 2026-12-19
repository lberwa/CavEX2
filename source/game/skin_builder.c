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

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../lodepng/lodepng.h"
#include "../miikit/mii.h"
#include "skin_builder.h"

#define SKIN_PARTS_MAX 32 /* per category */
#define SKIN_PIXELS (SKIN_W * SKIN_H)

typedef uint8_t rgb_t[3];

static const rgb_t pal_skin[] = {
	{255, 224, 196}, {241, 194, 157}, {224, 172, 128},
	{198, 134, 94},	 {141, 85, 54},	  {92, 58, 38},
};
static const rgb_t pal_hair[] = {
	{38, 32, 34},	{80, 52, 32},	{140, 92, 48},	{226, 194, 116},
	{176, 72, 34},	{176, 176, 180}, {64, 96, 200}, {226, 112, 170},
};
static const rgb_t pal_eyes[] = {
	{110, 70, 40},	{60, 110, 200}, {60, 150, 70},
	{130, 140, 150}, {150, 120, 60}, {40, 32, 32},
};
static const rgb_t pal_cloth[SKIN_PALETTE_SIZE] = {
	{200, 50, 50},	 {230, 130, 40},  {230, 200, 60},  {70, 160, 70},
	{0, 160, 160},	 {90, 170, 230},  {50, 90, 200},   {40, 50, 110},
	{130, 70, 180},	 {230, 120, 170}, {236, 236, 236}, {56, 56, 62},
};

struct cat_info {
	const char* label; /* UI label */
	bool has_none;	   /* option 0 = nothing */
	const rgb_t* palette;
	int palette_count;
};

#define PAL(p) p, (int)(sizeof(p) / sizeof(p[0]))
static const struct cat_info cats[SKIN_CAT_COUNT] = {
	[SKIN_CAT_SKIN] = {"Skin tone", false, PAL(pal_skin)},
	[SKIN_CAT_FACE] = {"Face", false, NULL, 0},
	[SKIN_CAT_EYES] = {"Eyes", false, PAL(pal_eyes)},
	[SKIN_CAT_HAIR] = {"Hair", true, PAL(pal_hair)},
	[SKIN_CAT_TOP] = {"Top", false, PAL(pal_cloth)},
	[SKIN_CAT_TROUSERS] = {"Trousers", false, PAL(pal_cloth)},
	[SKIN_CAT_SHOES] = {"Shoes", false, PAL(pal_cloth)},
	[SKIN_CAT_BEARD] = {"Beard", true, PAL(pal_hair)},
	[SKIN_CAT_GLASSES] = {"Glasses", true, NULL, 0},
};

/* compose order: later parts lie over earlier ones */
static const enum skin_cat order[SKIN_CAT_COUNT] = {
	SKIN_CAT_SKIN,	SKIN_CAT_FACE, SKIN_CAT_EYES,
	SKIN_CAT_TROUSERS, SKIN_CAT_SHOES, SKIN_CAT_TOP,
	SKIN_CAT_HAIR,	SKIN_CAT_BEARD, SKIN_CAT_GLASSES,
};

/* the decoded template file; parts[c][k] points into it: option k of
 * category c (NULL for "none") */
static uint8_t* atlas;
static const uint8_t* parts[SKIN_CAT_COUNT][SKIN_PARTS_MAX];
static int part_count[SKIN_CAT_COUNT];

void skin_parts_free(void) {
	free(atlas);
	atlas = NULL;
	memset(parts, 0, sizeof(parts));
	memset(part_count, 0, sizeof(part_count));
}

static bool slot_empty(const uint8_t* slot) {
	for(int k = 0; k < SKIN_PIXELS; k++)
		if(slot[k * 4 + 3])
			return false;
	return true;
}

int skin_parts_load(const char* file) {
	skin_parts_free();
	unsigned char* img = NULL;
	unsigned w, h;
	if(lodepng_decode32_file(&img, &w, &h, file) || w != SKIN_W
	   || h % SKIN_H) {
		free(img);
		return 0;
	}
	atlas = img;
	/* the categories one after the other, each ended by an empty slot */
	int slots = (int)(h / SKIN_H), slot = 0, found = 0;
	for(int c = 0; c < SKIN_CAT_COUNT && slot < slots; c++) {
		int k = cats[c].has_none ? 1 : 0;
		for(; slot < slots && k < SKIN_PARTS_MAX; slot++, k++) {
			const uint8_t* p = atlas + (size_t)slot * SKIN_PIXELS * 4;
			if(slot_empty(p))
				break;
			parts[c][k] = p;
			found++;
		}
		part_count[c] = k;
		/* more parts than SKIN_PARTS_MAX are skipped */
		while(slot < slots
			  && !slot_empty(atlas + (size_t)slot * SKIN_PIXELS * 4))
			slot++;
		slot++; /* the separator */
	}
	return found;
}

int skin_parts_count(enum skin_cat c) {
	if((unsigned)c >= SKIN_CAT_COUNT)
		return 1;
	return part_count[c] > 0 ? part_count[c] : 1;
}

int skin_palette_count(enum skin_cat c) {
	if((unsigned)c >= SKIN_CAT_COUNT)
		return 0;
	return cats[c].palette_count;
}

bool skin_palette_color(enum skin_cat c, int i, uint8_t rgb[3]) {
	if(i < 0 || i >= skin_palette_count(c))
		return false;
	memcpy(rgb, cats[c].palette[i], 3);
	return true;
}

const char* skin_cat_name(enum skin_cat c) {
	if((unsigned)c >= SKIN_CAT_COUNT)
		return "";
	return cats[c].label;
}

void skin_recipe_default(struct skin_recipe* r) {
	memset(r, 0, sizeof(*r));
	r->color[SKIN_CAT_SKIN] = 1;
	r->part[SKIN_CAT_HAIR] = 1;
	r->color[SKIN_CAT_HAIR] = 1;
	r->color[SKIN_CAT_TOP] = 4;
	r->color[SKIN_CAT_TROUSERS] = 7;
	r->color[SKIN_CAT_SHOES] = 11;
	r->color[SKIN_CAT_BEARD] = 1;
}

void skin_recipe_random(struct skin_recipe* r, uint32_t seed) {
	uint32_t s = seed * 2654435761u + 1;
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		s = s * 1103515245u + 12345u;
		uint32_t a = s >> 8;
		s = s * 1103515245u + 12345u;
		uint32_t b = s >> 8;
		int n = skin_parts_count(c);
		r->part[c] = (uint8_t)(a % (uint32_t)n);
		/* beards and glasses are the exception, not the rule */
		if((c == SKIN_CAT_BEARD || c == SKIN_CAT_GLASSES) && (a >> 4) % 3)
			r->part[c] = 0;
		int p = skin_palette_count(c);
		r->color[c] = p ? (uint8_t)(b % (uint32_t)p) : 0;
	}
	/* hair and beard of the same colour */
	r->color[SKIN_CAT_BEARD] = r->color[SKIN_CAT_HAIR];
}

/* RFL's colours (as in MiiKit's miidraw.c) */
static const rgb_t mii_skin[6] = {
	{240, 216, 196}, {255, 188, 128}, {216, 136, 80},
	{255, 176, 144}, {152, 80, 48},	  {82, 46, 28},
};
static const rgb_t mii_hair[8] = {
	{30, 26, 24},	 {56, 32, 21},	 {85, 38, 23},	 {112, 64, 36},
	{114, 114, 120}, {73, 54, 26},	 {122, 89, 40},	 {193, 159, 100},
};
static const rgb_t mii_eye[6] = {
	{0, 0, 0},		{124, 128, 128}, {112, 80, 64},
	{112, 110, 64}, {88, 104, 184},	 {72, 128, 104},
};
static const rgb_t mii_fav[12] = {
	{184, 64, 48},	{240, 120, 40}, {248, 216, 32},	 {128, 200, 40},
	{0, 116, 40},	{32, 72, 152},	{64, 160, 216},	 {232, 96, 120},
	{112, 44, 168}, {72, 56, 24},	{224, 224, 224}, {24, 24, 20},
};

/* the palette entry of a category closest to a colour */
static uint8_t nearest(enum skin_cat c, const uint8_t* rgb) {
	int best = 0;
	long best_d = -1;
	for(int i = 0; i < cats[c].palette_count; i++) {
		const uint8_t* p = cats[c].palette[i];
		long d = 0;
		for(int k = 0; k < 3; k++)
			d += (long)(p[k] - rgb[k]) * (p[k] - rgb[k]);
		if(best_d < 0 || d < best_d) {
			best_d = d;
			best = i;
		}
	}
	return (uint8_t)best;
}

#define MII_PICK(table, v)                                                     \
	table[(v) < sizeof(table) / sizeof(table[0]) ? (v) : 0]

void skin_recipe_from_mii(const uint8_t* raw, struct skin_recipe* r) {
	mii m;
	mii_unpack(raw, &m);
	skin_recipe_default(r);
	r->color[SKIN_CAT_SKIN] = nearest(SKIN_CAT_SKIN, MII_PICK(mii_skin, m.face_color));
	r->color[SKIN_CAT_EYES] = nearest(SKIN_CAT_EYES, MII_PICK(mii_eye, m.eye_color));
	/* hair parts: 1 short, 2 long */
	r->part[SKIN_CAT_HAIR] = m.sex == MII_FEMALE ? 2 : 1;
	r->color[SKIN_CAT_HAIR] = nearest(SKIN_CAT_HAIR, MII_PICK(mii_hair, m.hair_color));
	r->color[SKIN_CAT_TOP] = nearest(SKIN_CAT_TOP, MII_PICK(mii_fav, m.fav_color));
	/* the Mii's trousers are grey */
	r->color[SKIN_CAT_TROUSERS] = nearest(SKIN_CAT_TROUSERS, (const uint8_t[]) {72, 72, 76});
	/* beard parts: 2 full beard, 3 moustache */
	r->part[SKIN_CAT_BEARD] = m.beard_type ? 2 : m.mustache ? 3 : 0;
	r->color[SKIN_CAT_BEARD] = nearest(SKIN_CAT_BEARD, MII_PICK(mii_hair, m.beard_color));
	r->part[SKIN_CAT_GLASSES] = m.glass_type ? 1 : 0;
}

/* opaque area of the classic layout, used without a skin_0.png */
static bool in_body(int x, int y) {
	if(y < 8)
		return x >= 8 && x < 24;
	if(y < 16)
		return x < 32;
	if(y < 20)
		return (x >= 4 && x < 12) || (x >= 20 && x < 36) || (x >= 44 && x < 52);
	return x < 56;
}

static void lay(uint8_t* dst, const uint8_t* src, const uint8_t* tint) {
	for(int k = 0; k < SKIN_PIXELS; k++) {
		const uint8_t* s = src + k * 4;
		uint8_t* d = dst + k * 4;
		unsigned a = s[3];
		if(!a)
			continue;
		uint8_t col[3] = {s[0], s[1], s[2]};
		if(tint && s[0] == s[1] && s[1] == s[2]) {
			for(int i = 0; i < 3; i++)
				col[i] = (uint8_t)(s[0] * tint[i] / 255);
		}
		if(a == 255) {
			d[0] = col[0];
			d[1] = col[1];
			d[2] = col[2];
			d[3] = 255;
		} else {
			unsigned da = d[3] * (255 - a) / 255;
			unsigned oa = a + da;
			for(int i = 0; i < 3; i++)
				d[i] = (uint8_t)((col[i] * a + d[i] * da) / oa);
			d[3] = (uint8_t)oa;
		}
	}
}

void skin_compose(const struct skin_recipe* r, uint8_t* rgba) {
	memset(rgba, 0, SKIN_PIXELS * 4);
	for(int i = 0; i < SKIN_CAT_COUNT; i++) {
		enum skin_cat c = order[i];
		int k = r->part[c] < skin_parts_count(c) ? r->part[c] : 0;
		int pc = cats[c].palette_count;
		const uint8_t* tint = NULL;
		if(pc)
			tint = cats[c].palette[r->color[c] < pc ? r->color[c] : 0];
		if(parts[c][k]) {
			lay(rgba, parts[c][k], tint);
		} else if(c == SKIN_CAT_SKIN) {
			/* no template: a flat body in the skin tone */
			for(int y = 0; y < SKIN_H; y++) {
				for(int x = 0; x < SKIN_W; x++) {
					if(!in_body(x, y))
						continue;
					uint8_t* d = rgba + (x + y * SKIN_W) * 4;
					d[0] = tint[0];
					d[1] = tint[1];
					d[2] = tint[2];
					d[3] = 255;
				}
			}
		}
	}
}
