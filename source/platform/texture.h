/*
	Copyright (c) 2023 ByteBit/xtreme8000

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

#ifndef TEXTURE_H
#define TEXTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef PLATFORM_WII
#include <gccore.h>
#endif

#ifdef PLATFORM_PC
#include <GL/glew.h>
#endif

enum tex_format {
	TEX_FMT_RGB16,
	TEX_FMT_RGBA16,
	TEX_FMT_RGBA32,
	TEX_FMT_I8,
	TEX_FMT_IA4,
};

struct tex_gfx {
#ifdef PLATFORM_WII
	GXTexObj obj;
#endif
#ifdef PLATFORM_PC
	GLuint id;
#endif
#ifdef PLATFORM_DS
	int name;        /* non-zero while the texture is in VRAM */
	int ds_width;    /* size of the VRAM copy (power of two, <= 256) */
	int ds_height;
	/* RAM copy, uploaded to VRAM on demand (see platform/ds/texture.c):
	 * ds_comp = 4x4 compressed (texel words, block index halfwords,
	 * palette), else ds_texels = direct 16 bit texels as a fallback */
	uint8_t* ds_comp;
	uint32_t ds_comp_palette; /* palette entries in ds_comp */
	uint16_t* ds_texels;
	uint32_t ds_vram;      /* texture VRAM offset while resident */
	uint32_t ds_vram_pal;  /* palette VRAM offset while resident */
	uint32_t ds_param;     /* TEXIMAGE_PARAM while resident */
	uint32_t ds_last_used; /* frame stamp of the last bind (LRU eviction) */
	bool ds_repeat;        /* wrap mode */
	bool ds_registered;    /* listed in the DS texture cache */
#endif
	size_t width, height;
	enum tex_format fmt;
	uint8_t* data;
};

#ifdef PLATFORM_DS
/* Sets tex as the texture of the following polygons (NULL: none),
 * uploading it from its RAM copy first if needed (platform/ds/texture.c). */
void tex_ds_bind(struct tex_gfx* tex);
void tex_ds_next_frame(void);
/* Block tiles (platform/ds/texture.c): every tile of the block atlas is also
 * a texture of its own that repeats, so a quad can span several blocks.
 * tex_ds_block_tile: texture parameter (TEXIMAGE_PARAM) of the tile at an
 * atlas pixel position and the atlas position of its top left texel; false
 * if there are no tiles or the position is outside of them.
 * tex_ds_tiles_palette: the palette base (PLTT_BASE) all tiles share. */
bool tex_ds_tiles_ready(void);
bool tex_ds_block_tile(uint16_t atlas_x, uint16_t atlas_y, uint32_t* param,
					   uint16_t* origin_x, uint16_t* origin_y);
uint32_t tex_ds_tiles_palette(void);
#endif

extern struct tex_gfx texture_fog;
	extern struct tex_gfx texture_terrain;
	extern struct tex_gfx texture_terrain2;
	extern struct tex_gfx texture_particles;
	// Raw (un-atlased) particles.png for custom UV sampling (eg. enchanting book).
	extern struct tex_gfx texture_particles_raw;
	extern struct tex_gfx texture_items;
	extern struct tex_gfx texture_mobs;
	extern struct tex_gfx texture_minecart;

extern struct tex_gfx texture_creeper;
extern struct tex_gfx texture_pig;
extern struct tex_gfx texture_sheep;
extern struct tex_gfx texture_sheep_fur;

extern struct tex_gfx texture_font;
extern struct tex_gfx texture_anim;
extern struct tex_gfx texture_gui_inventory;
extern struct tex_gfx texture_gui_creative_inventory;
extern struct tex_gfx texture_gui_crafting;
extern struct tex_gfx texture_gui_dispenser;
extern struct tex_gfx texture_gui_furnace;
extern struct tex_gfx texture_gui_brewing_stand;
extern struct tex_gfx texture_gui_chest;
extern struct tex_gfx texture_gui_double_chest;
extern struct tex_gfx texture_gui_enchanting_table;
extern struct tex_gfx texture_gui2;
extern struct tex_gfx texture_controls;
extern struct tex_gfx texture_pointer;
extern struct tex_gfx texture_clouds;
extern struct tex_gfx texture_sun;
extern struct tex_gfx texture_moon;
extern struct tex_gfx texture_shadow;
extern struct tex_gfx texture_water;
extern struct tex_gfx texture_lava;
extern struct tex_gfx texture_pumpkin_blur;

extern struct tex_gfx texture_mob_char;

extern struct tex_gfx texture_armor_chain1;
extern struct tex_gfx texture_armor_chain2;
extern struct tex_gfx texture_armor_cloth1;
extern struct tex_gfx texture_armor_cloth2;
extern struct tex_gfx texture_armor_gold1;
extern struct tex_gfx texture_armor_gold2;
extern struct tex_gfx texture_armor_iron1;
extern struct tex_gfx texture_armor_iron2;
extern struct tex_gfx texture_armor_diamond1;
extern struct tex_gfx texture_armor_diamond2;

extern struct tex_gfx texture_bg[6];
extern struct tex_gfx texture_server[12];

void tex_init_pre(void);
void tex_init(void);

/* Wird waehrend tex_init auf true gesetzt, wenn eine der WICHTIGEN Texturen
   (default.png = Font, gui_2.png) fehlt. Loest in main() das Nachladen ueber
   init.py mit dem Argument "no_resources" aus. */
extern bool g_missing_resources;

uint8_t* tex_read(const char* filename, size_t* width, size_t* height);


void tex_gfx_load(struct tex_gfx* tex, void* img, size_t width, size_t height,
				  enum tex_format type, bool linear);
/* Laedt filename in tex. Fehlt die Datei, wird stattdessen ein magenta/schwarzes
   "missing texture"-Karomuster geladen und false zurueckgegeben. */
/* Frees the GPU object and all copies of a texture loaded with
 * tex_gfx_load and zeroes *tex. Safe on a zeroed struct. On the Wii it waits
 * for the GPU to finish first, so a texture used in the current frame can be
 * freed. */
void tex_gfx_unload(struct tex_gfx* tex);
bool tex_gfx_load_file(struct tex_gfx* tex, const char* filename,
					   enum tex_format type, bool linear);
void tex_gfx_bind(struct tex_gfx* tex, int slot);
void tex_gfx_lookup(struct tex_gfx* tex, int x, int y, uint8_t* color);
void tex_gfx_wrap_mode(struct tex_gfx* tex, bool repeat);

#endif
