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

#ifndef GAME_MII_PARTS_H
#define GAME_MII_PARTS_H

/* A finished Mii as a Wii built it with MiiKit (source/miikit): its meshes
 * and textures, so a PC without the Wii's Mii faces can draw it. The Wii
 * writes it (platform/wii/mii_render.c), it travels with the skin, the PC
 * draws it (platform/pc/mii_render.c). Portable: no platform code.
 *
 * Big-endian: 'MIIP', u16 version 1; f32 body_scale[2], head_y,
 * shoulder[3], hip[3], arm_len, shoe[2]; u8 texture count, each u16 w, h
 * (0: none), u8 wrap_s, wrap_t, then RGB5A3 tiles (MiiKit's
 * mii_tex_rgb5a3); u8 part count, each u16 nverts (0: none), u8 pos_frac,
 * st_frac, u32 color, i8 tex, u8 flip, s16 pos[3n], s8 nrm[3n], s16 st[2n],
 * u32 corners, u16 idx[corners]. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MII_PARTS_MAX (256u * 1024u)
#define MII_PARTS_TEX_MAX 1024 /* a texture's side */

/* MiiKit's MII_TEX_* and, last, the normal expression's face mask */
enum {
	MII_PARTS_TEX_FACE,
	MII_PARTS_TEX_CAP,
	MII_PARTS_TEX_NOSELINE,
	MII_PARTS_TEX_GLASS,
	MII_PARTS_TEX_MASK,
	MII_PARTS_TEXTURES
};
/* MiiKit's MII_PARTS: the head's (MII_PART_*) then the body's */
#define MII_PARTS_COUNT 16

struct mii_parts_tex {
	uint16_t w, h; /* 0: none */
	uint8_t wrap_s, wrap_t; /* 0 clamp, 1 repeat, 2 mirror */
	uint8_t* rgb5a3;		/* mii_parts_tex_size bytes */
};

/* MiiKit's packed mesh: positions with pos_frac fraction bits, normals
 * /64, texture coordinates with st_frac; three corners a triangle */
struct mii_parts_mesh {
	uint16_t nverts; /* 0: none */
	uint8_t pos_frac, st_frac;
	uint32_t color; /* 0xRRGGBBAA, without a texture */
	int8_t tex;		/* MII_PARTS_TEX_*, or -1 */
	uint8_t flip;	/* mirrored: triangles wind the other way */
	int16_t* pos;	/* 3 * nverts */
	int8_t* nrm;	/* 3 * nverts */
	int16_t* st;	/* 2 * nverts */
	uint32_t corners;
	uint16_t* idx;
};

struct mii_parts {
	float body_scale[2], head_y, shoulder[3], hip[3], arm_len, shoe[2];
	struct mii_parts_tex tex[MII_PARTS_TEXTURES];
	struct mii_parts_mesh part[MII_PARTS_COUNT];
};

uint32_t mii_parts_tex_size(int w, int h);
/* *out is malloc'd; false if out of memory or over MII_PARTS_MAX */
bool mii_parts_write(const struct mii_parts* p, uint8_t** out, size_t* len);
/* checks everything (sizes, indexes, textures) and copies it into out
 * (free with mii_parts_free); false: malformed, out untouched */
bool mii_parts_parse(const uint8_t* blob, size_t len, struct mii_parts* out);
void mii_parts_free(struct mii_parts* p);
/* a texture as RGBA (w * h * 4 bytes) */
void mii_parts_rgba(const struct mii_parts_tex* t, uint8_t* rgba);

#endif
