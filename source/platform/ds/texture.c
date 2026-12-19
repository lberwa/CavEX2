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

/* Nintendo DS texture backend (libnds videoGL).
 *
 * Hardware limits that shape this file:
 *  - texture sizes must be powers of two (8..1024 per axis); every image is
 *    resampled (nearest neighbour) to the next power of two, capped at
 *    DS_TEX_MAX, so non-power-of-two GUI images get stretched to fit.
 *    Texture coordinates are normalized in gfx.c, so the stretch is invisible
 *    to the callers.
 *  - all textures share the 512 KiB of VRAM banks A-D. Everything is stored
 *    as GL_RGBA (15 bit colour + 1 bit alpha, 2 bytes per texel).
 *
 * VRAM cache: every texture keeps its converted texels in main RAM
 * (tex->ds_texels, the DSi has 16 MiB) and is only copied to VRAM when it is
 * bound for drawing (tex_ds_vram_name()). When VRAM is full, the least
 * recently used textures are evicted. A texture used in the current or the
 * previous frame is never evicted: the 3D engine renders the previous frame
 * while the current one is submitted. Backgrounds (TEX_FMT_RGB16: panorama,
 * sun, moon) are capped at DS_TEX_MAX_BG, everything except the block atlas
 * and the font at DS_TEX_MAX_DEFAULT.
 *  - no texture filtering: the "linear" flag is ignored.
 *  - alpha is 1 bit: pixels with alpha < 128 become fully transparent.
 *
 * I8 and IA4 images keep a linear CPU copy in tex->data for tex_gfx_lookup()
 * (font width measurement, cloud generation). */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nds.h>

/* Size caps per axis. The GUI (512x384 logical) is drawn at half size on the
 * 256x192 screen and nearest sampling skips every second texel anyway, so
 * halving most textures costs almost nothing visible and saves VRAM, RAM
 * and upload time. Only the block atlas (large on screen up close) and the
 * font (legibility) keep the full size. */
#define DS_TEX_MAX 256
#define DS_TEX_MAX_DEFAULT 128
/* Backgrounds (TEX_FMT_RGB16: menu panorama, sun, moon). The six panorama
 * faces take 6 * 32 KiB of VRAM at 128x128 and are only used in the menus;
 * 256x256 (768 KiB) would not fit the 512 KiB of texture VRAM. */
#define DS_TEX_MAX_BG 128
#define DS_TEX_CACHE_MAX 256

/* all loaded textures, candidates for upload/eviction */
static struct tex_gfx* ds_tex_cache[DS_TEX_CACHE_MAX];
static size_t ds_tex_cache_count;
static uint32_t ds_tex_frame = 2;

void tex_init_pre(void) {
}

/* Called once per frame by gfx_flip_buffers(). */
void tex_ds_next_frame(void) {
	ds_tex_frame++;
}

/* Smallest power of two >= v, clamped to [8, max]. */
static int ds_tex_pow2(size_t v, int max) {
	int p = 8;
	while(p < (int)v && p < max)
		p <<= 1;
	return p;
}

static void ds_tex_register(struct tex_gfx* tex) {
	if(tex->ds_registered || ds_tex_cache_count >= DS_TEX_CACHE_MAX)
		return;
	ds_tex_cache[ds_tex_cache_count++] = tex;
	tex->ds_registered = true;
}

/* TEXTURE_SIZE_8 == 0, each step doubles the size. */
static int ds_tex_size_enum(int size) {
	int e = TEXTURE_SIZE_8;
	while((8 << e) < size)
		e++;
	return e;
}

/* --- VRAM management ------------------------------------------------------
 * The texture VRAM and the palette VRAM are managed here instead of by
 * videoGL, which has no support for the 4x4 compressed format. Only banks A
 * and B hold textures; C and D show the two screens (ds/screens.c):
 *  - slot 0 (bank A) holds compressed texel data (2 bits per texel); the
 *    hardware reads the block index data from the first half of slot 1
 *    (bank B) at half the offset. Direct textures may use slot 0 as well.
 *  - the second half of slot 1 (the index area of slot 2, which has no
 *    texture bank) holds direct 16 bit textures (textures that could not be
 *    compressed, e.g. with soft alpha),
 *  - banks E, F and G (palette slots 0-5, 96 KiB) hold the palettes of the
 *    compressed textures.
 * Textures not used by the current or the previous frame are evicted when
 * space runs out. */
#define DS_SLOT_SIZE 0x20000
#define DS_ARENA_MAX_BLOCKS 256

struct ds_arena {
	uint32_t start, end;
	uint32_t align;
	uint32_t count;
	struct {
		uint32_t start, size;
	} used[DS_ARENA_MAX_BLOCKS]; /* sorted by start */
};

static struct ds_arena ds_arena_slot0
	= {.start = 0, .end = DS_SLOT_SIZE, .align = 8};
static struct ds_arena ds_arena_direct
	= {.start = DS_SLOT_SIZE + DS_SLOT_SIZE / 2, .end = 2 * DS_SLOT_SIZE,
	   .align = 8};

/* arena a block at offset belongs to */
static struct ds_arena* ds_arena_of(uint32_t offset) {
	return offset < DS_SLOT_SIZE ? &ds_arena_slot0 : &ds_arena_direct;
}
static struct ds_arena ds_arena_palette
	= {.start = 0, .end = 0x18000, .align = 16};

/* First fit. Returns false if there is no gap large enough. */
static bool ds_arena_alloc(struct ds_arena* a, uint32_t size, uint32_t* out) {
	size = (size + a->align - 1) & ~(a->align - 1);
	if(a->count >= DS_ARENA_MAX_BLOCKS)
		return false;

	uint32_t pos = a->start;
	uint32_t k = 0;
	for(; k <= a->count; k++) {
		uint32_t gap_end = (k < a->count) ? a->used[k].start : a->end;
		if(gap_end >= pos && gap_end - pos >= size)
			break;
		if(k < a->count)
			pos = a->used[k].start + a->used[k].size;
	}
	if(k > a->count)
		return false;

	memmove(&a->used[k + 1], &a->used[k], (a->count - k) * sizeof(a->used[0]));
	a->used[k].start = pos;
	a->used[k].size = size;
	a->count++;
	*out = pos;
	return true;
}

static void ds_arena_free(struct ds_arena* a, uint32_t start) {
	for(uint32_t k = 0; k < a->count; k++) {
		if(a->used[k].start == start) {
			memmove(&a->used[k], &a->used[k + 1],
					(a->count - k - 1) * sizeof(a->used[0]));
			a->count--;
			return;
		}
	}
}

/* Copies to texture VRAM (offset in the 512 KiB texture space). The banks
 * are switched to the CPU for the copy; VRAM takes no 8 bit writes. */
static void ds_vram_write(uint32_t offset, const void* src, size_t bytes) {
	/* only A and B: C and D belong to the screens. In LCD mode B follows A
	 * directly, like slot 1 follows slot 0. */
	vramSetBankA(VRAM_A_LCD);
	vramSetBankB(VRAM_B_LCD);
	vu16* dst = (vu16*)((uint8_t*)VRAM_A + offset);
	const uint16_t* s = src;
	for(size_t k = 0; k < bytes / 2; k++)
		dst[k] = s[k];
	vramSetBankA(VRAM_A_TEXTURE_SLOT0);
	vramSetBankB(VRAM_B_TEXTURE_SLOT1);
}

/* Copies to palette VRAM; mapped to the CPU, banks E, F and G follow each
 * other just like the palette slots 0-3, 4 and 5 they back. */
static void ds_palette_write(uint32_t offset, const uint16_t* src,
							 size_t count) {
	vramSetBankE(VRAM_E_LCD);
	vramSetBankF(VRAM_F_LCD);
	vramSetBankG(VRAM_G_LCD);
	vu16* dst = (vu16*)((uint8_t*)VRAM_E + offset);
	for(size_t k = 0; k < count; k++)
		dst[k] = src[k];
	vramSetBankE(VRAM_E_TEX_PALETTE);
	vramSetBankF(VRAM_F_TEX_PALETTE_SLOT4);
	vramSetBankG(VRAM_G_TEX_PALETTE_SLOT5);
}

static void ds_tex_vram_free(struct tex_gfx* tex) {
	if(!tex->name)
		return;
	if(tex->ds_comp) {
		ds_arena_free(&ds_arena_slot0, tex->ds_vram);
		ds_arena_free(&ds_arena_palette, tex->ds_vram_pal);
	} else {
		ds_arena_free(ds_arena_of(tex->ds_vram), tex->ds_vram);
	}
	tex->name = 0;
}

/* Evicts the least recently used texture that is not in use by the current
 * or the previous frame. Returns false if there is none. */
static bool ds_tex_evict_one(const struct tex_gfx* keep) {
	struct tex_gfx* victim = NULL;

	for(size_t k = 0; k < ds_tex_cache_count; k++) {
		struct tex_gfx* t = ds_tex_cache[k];
		if(t == keep || !t->name || t->ds_last_used + 1 >= ds_tex_frame)
			continue;
		if(!victim || t->ds_last_used < victim->ds_last_used)
			victim = t;
	}

	if(!victim)
		return false;

	ds_tex_vram_free(victim);
	return true;
}


static uint32_t ds_tex_param(const struct tex_gfx* tex, uint32_t format) {
	return ((tex->ds_vram >> 3) & 0xFFFF)
		| (tex->ds_repeat ? (BIT(16) | BIT(17)) : 0)
		| ((uint32_t)ds_tex_size_enum(tex->ds_width) << 20)
		| ((uint32_t)ds_tex_size_enum(tex->ds_height) << 23)
		| (format << 26);
}

/* Puts the texture into VRAM, evicting others if needed. */
/* uploads so far: an upload maps banks A and B away from the 3D engine for
 * a moment, the frame drawn then may show broken texels (main.c redraws
 * the bottom screen, its image would keep them) */
unsigned tex_ds_uploads;

static bool ds_tex_upload(struct tex_gfx* tex) {
	tex_ds_uploads++;
	size_t texels = (size_t)tex->ds_width * tex->ds_height;

	if(tex->ds_comp) {
		size_t blocks = texels / 16;
		/* a fully transparent texture has no palette, it gets a minimal one
		 * so that every resident texture owns a palette block */
		size_t pal_bytes = tex->ds_comp_palette * 2;
		if(pal_bytes < 16)
			pal_bytes = 16;
		uint32_t off, pal = 0;
		for(;;) {
			bool ok = ds_arena_alloc(&ds_arena_slot0, blocks * 4, &off);
			if(ok && ds_arena_alloc(&ds_arena_palette, pal_bytes, &pal))
				break;
			if(ok)
				ds_arena_free(&ds_arena_slot0, off);
			if(!ds_tex_evict_one(tex))
				return false;
		}
		/* block index data: slot 1, at half the offset */
		uint32_t index_off = DS_SLOT_SIZE + off / 2;
		const uint8_t* c = tex->ds_comp;
		ds_vram_write(off, c, blocks * 4);
		ds_vram_write(index_off, c + blocks * 4, blocks * 2);
		if(tex->ds_comp_palette)
			ds_palette_write(pal, (const uint16_t*)(c + blocks * 6),
							 tex->ds_comp_palette);

		tex->ds_vram = off;
		tex->ds_vram_pal = pal;
		tex->ds_param = ds_tex_param(tex, GL_COMPRESSED);
		tex->name = 1;
		return true;
	}

	if(!tex->ds_texels)
		return false;

	uint32_t off;
	while(!ds_arena_alloc(&ds_arena_direct, texels * 2, &off)
		  && !ds_arena_alloc(&ds_arena_slot0, texels * 2, &off)) {
		if(!ds_tex_evict_one(tex))
			return false;
	}
	ds_vram_write(off, tex->ds_texels, texels * 2);
	tex->ds_vram = off;
	tex->ds_vram_pal = 0;
	tex->ds_param = ds_tex_param(tex, GL_RGBA);
	tex->name = 1;
	return true;
}

void tex_ds_bind(struct tex_gfx* tex) {
	if(tex) {
		tex->ds_last_used = ds_tex_frame;
		if(!tex->name)
			ds_tex_upload(tex);
	}

	if(tex && tex->name) {
		GFX_TEX_FORMAT = tex->ds_param;
		GFX_PAL_FORMAT = tex->ds_vram_pal >> 4;
	} else {
		GFX_TEX_FORMAT = 0;
	}
}

/* --- 4x4 texel compression ------------------------------------------------
 * Each 4x4 block: 32 bits of 2 bit texel indices (row by row, texel 0 in
 * bits 0-1) and a 16 bit index word (bits 0-13: palette offset in 4 byte
 * units, bits 14-15: mode). Mode 2 uses four palette colors, mode 0 three
 * and index 3 is transparent. A block with up to four (three with
 * transparency) colors is exact, otherwise the colors are reduced with a
 * few k-means steps. Identical palettes are stored once. The DS output has
 * 5 bits per channel; on the game's 16x16 textures the difference is hard
 * to see, and the textures shrink to 3 bits per texel. */
static inline int ds_color_dist(uint16_t a, uint16_t b) {
	int dr = (int)(a & 31) - (int)(b & 31);
	int dg = (int)((a >> 5) & 31) - (int)((b >> 5) & 31);
	int db = (int)((a >> 10) & 31) - (int)((b >> 10) & 31);
	return dr * dr + dg * dg + db * db;
}

/* Reduces the n distinct colors (with their counts) to k representatives. */
static void ds_block_colors(const uint16_t* colors, const uint8_t* counts,
							int n, int k, uint16_t* out) {
	if(n <= k) {
		for(int j = 0; j < k; j++)
			out[j] = colors[j < n ? j : 0];
		return;
	}

	/* farthest point start: brightest color, then the color farthest
	 * from the chosen ones */
	int best = 0, best_v = -1;
	for(int i = 0; i < n; i++) {
		int v = (colors[i] & 31) + ((colors[i] >> 5) & 31)
			+ ((colors[i] >> 10) & 31);
		if(v > best_v) {
			best_v = v;
			best = i;
		}
	}
	out[0] = colors[best];
	for(int j = 1; j < k; j++) {
		int far = 0, far_d = -1;
		for(int i = 0; i < n; i++) {
			int d = 1 << 30;
			for(int m = 0; m < j; m++) {
				int dm = ds_color_dist(colors[i], out[m]);
				if(dm < d)
					d = dm;
			}
			if(d > far_d) {
				far_d = d;
				far = i;
			}
		}
		out[j] = colors[far];
	}

	for(int iter = 0; iter < 4; iter++) {
		int sum[4][3] = {{0}}, weight[4] = {0};
		for(int i = 0; i < n; i++) {
			int m_best = 0, d_best = 1 << 30;
			for(int m = 0; m < k; m++) {
				int d = ds_color_dist(colors[i], out[m]);
				if(d < d_best) {
					d_best = d;
					m_best = m;
				}
			}
			sum[m_best][0] += (colors[i] & 31) * counts[i];
			sum[m_best][1] += ((colors[i] >> 5) & 31) * counts[i];
			sum[m_best][2] += ((colors[i] >> 10) & 31) * counts[i];
			weight[m_best] += counts[i];
		}
		for(int m = 0; m < k; m++) {
			if(!weight[m])
				continue;
			int w = weight[m];
			out[m] = (uint16_t)(((sum[m][0] + w / 2) / w)
								| (((sum[m][1] + w / 2) / w) << 5)
								| (((sum[m][2] + w / 2) / w) << 10));
		}
	}
}

/* Compresses direct texels (bit 15 = opaque). Returns the blob (texel words,
 * index words, palette) or NULL if out of memory. */
static uint8_t* ds_tex_compress(const uint16_t* texels, int width, int height,
								uint32_t* palette_count) {
	int bw = width / 4, bh = height / 4;
	size_t blocks = (size_t)bw * bh;
	size_t hash_size = 16;
	while(hash_size < blocks * 2)
		hash_size <<= 1;

	uint32_t* words = malloc(blocks * 4);
	uint16_t* index = malloc(blocks * 2);
	uint16_t* palette = malloc(blocks * 4 * 2);
	uint32_t* hash = calloc(hash_size, sizeof(uint32_t));
	uint8_t* blob = NULL;
	size_t pal_n = 0;

	if(!words || !index || !palette || !hash)
		goto done;

	for(int by = 0; by < bh; by++) {
		for(int bx = 0; bx < bw; bx++) {
			uint16_t px[16];
			uint16_t colors[16];
			uint8_t counts[16];
			int n = 0, opaque = 0;
			for(int k = 0; k < 16; k++) {
				px[k] = texels[(by * 4 + k / 4) * width + bx * 4 + k % 4];
				if(!(px[k] & BIT(15)))
					continue;
				opaque++;
				uint16_t c = px[k] & 0x7FFF;
				int i = 0;
				while(i < n && colors[i] != c)
					i++;
				if(i == n) {
					colors[n] = c;
					counts[n++] = 0;
				}
				counts[i]++;
			}

			size_t b = (size_t)by * bw + bx;
			if(opaque == 0) {
				words[b] = 0xFFFFFFFF; /* all index 3: transparent */
				index[b] = 0;          /* mode 0 */
				continue;
			}

			bool transparent = opaque < 16;
			int k = transparent ? 3 : 4;
			uint16_t pal[4];
			ds_block_colors(colors, counts, n, k, pal);
			if(transparent)
				pal[3] = pal[0];

			/* store the palette once */
			uint32_t h = 2166136261u;
			for(int j = 0; j < 4; j++)
				h = (h ^ pal[j]) * 16777619u;
			size_t slot = h & (hash_size - 1);
			uint32_t entry = 0;
			while(hash[slot]) {
				uint32_t e = hash[slot] - 1;
				if(!memcmp(palette + e, pal, sizeof(pal))) {
					entry = e;
					break;
				}
				slot = (slot + 1) & (hash_size - 1);
			}
			if(!hash[slot]) {
				entry = pal_n;
				memcpy(palette + pal_n, pal, sizeof(pal));
				pal_n += 4;
				hash[slot] = entry + 1;
			}

			uint32_t word = 0;
			for(int t = 0; t < 16; t++) {
				uint32_t v = 3;
				if(px[t] & BIT(15)) {
					int d_best = 1 << 30;
					for(int m = 0; m < k; m++) {
						int d = ds_color_dist(px[t] & 0x7FFF, pal[m]);
						if(d < d_best) {
							d_best = d;
							v = m;
						}
					}
				}
				word |= v << (t * 2);
			}
			words[b] = word;
			/* 4 palette entries = 8 bytes = 2 units of 4 bytes */
			index[b] = (uint16_t)((entry / 2) | (transparent ? 0 : 2 << 14));
		}
	}

	blob = malloc(blocks * 6 + pal_n * 2);
	if(blob) {
		memcpy(blob, words, blocks * 4);
		memcpy(blob + blocks * 4, index, blocks * 2);
		memcpy(blob + blocks * 6, palette, pal_n * 2);
		*palette_count = pal_n;
	}

done:
	free(words);
	free(index);
	free(palette);
	free(hash);
	return blob;
}

static uint16_t ds_tex_texel(const uint8_t* c, enum tex_format type) {
	uint8_t r = c[0], g = c[1], b = c[2], a = c[3];

	switch(type) {
		case TEX_FMT_RGB16: a = 255; break;
		case TEX_FMT_I8: {
			/* GX I8: intensity is used as colour and as alpha */
			uint8_t i = ((int)r + (int)g + (int)b) / 3;
			r = g = b = a = i;
		} break;
		case TEX_FMT_IA4: {
			uint8_t i = ((int)r + (int)g + (int)b) / 3;
			r = g = b = i;
		} break;
		default: break;
	}

	if(a < 128)
		return 0; /* alpha bit clear -> transparent */

	return BIT(15) | RGB15(r >> 3, g >> 3, b >> 3);
}

/* Linear CPU copy for tex_gfx_lookup(): 1 byte (I8) or 2 bytes (IA4,
 * intensity + alpha) per pixel at the original resolution. */
static uint8_t* ds_tex_lookup_copy(const uint8_t* img, size_t width,
								   size_t height, enum tex_format type) {
	size_t bpp = (type == TEX_FMT_IA4) ? 2 : 1;
	uint8_t* out = malloc(width * height * bpp);

	if(!out)
		return NULL;

	for(size_t k = 0; k < width * height; k++) {
		const uint8_t* c = img + k * 4;
		uint8_t i = ((int)c[0] + (int)c[1] + (int)c[2]) / 3;
		out[k * bpp] = i;
		if(bpp == 2)
			out[k * bpp + 1] = c[3];
	}

	return out;
}

/* --- block tiles ----------------------------------------------------------
 * The block atlas packs its 16x16 tiles side by side; a quad longer than one
 * block would run into the neighbour tiles. All tiles are therefore also
 * stored as one 4x4 compressed texture of 16 x (16 * count) texels: tile k
 * starts 64 bytes after tile k-1 (16 blocks of 4 bytes). TEXIMAGE_PARAM may
 * point anywhere into texture VRAM: with the address of one tile, size
 * 16x16 and repeat on, every tile is a repeating texture of its own, all
 * sharing one palette. Chunk display lists switch between them per quad
 * (see ds/displaylist.c), and the chunk mesher merges faces into larger
 * quads. Built from the full size atlas, never evicted (the parameters are
 * baked into the display lists). */
#define DS_TILE_SIZE 16
#define DS_TILE_MAX 256
#define DS_TILE_BYTES (DS_TILE_SIZE * DS_TILE_SIZE / 4) /* texel words */
static uint32_t ds_tiles_vram, ds_tiles_pal;
static int ds_tile_count; /* 0: no tiles */
static uint16_t ds_tile_columns, ds_tile_stride, ds_tile_padding;

static void ds_tiles_free(void) {
	if(!ds_tile_count)
		return;
	ds_arena_free(&ds_arena_slot0, ds_tiles_vram);
	ds_arena_free(&ds_arena_palette, ds_tiles_pal);
	ds_tile_count = 0;
}

static void ds_tiles_build(const uint8_t* rgba, size_t width, size_t height,
						   enum tex_format type) {
	ds_tiles_free();
#ifdef CAVEX_DS_NO_TILES
	return;
#endif

	uint16_t stride = tex_atlas_stride();
	uint16_t padding = tex_atlas_padding();
	uint16_t columns = tex_atlas_columns();
	if(stride < DS_TILE_SIZE || columns == 0 || height <= padding)
		return;
	int count = columns * (int)((height - padding) / stride);
	if(count <= 0 || count > DS_TILE_MAX)
		return; /* all or none: a list with a missing tile falls back */

	size_t texel_count = (size_t)DS_TILE_SIZE * DS_TILE_SIZE * count;
	uint16_t* texels = malloc(texel_count * 2);
	if(!texels)
		return;
	for(int tile = 0; tile < count; tile++) {
		size_t ox = (size_t)(tile % columns) * stride + padding;
		size_t oy = (size_t)(tile / columns) * stride + padding;
		for(int y = 0; y < DS_TILE_SIZE; y++) {
			for(int x = 0; x < DS_TILE_SIZE; x++) {
				size_t sx = ox + x, sy = oy + y;
				texels[(tile * DS_TILE_SIZE + y) * DS_TILE_SIZE + x]
					= (sx < width && sy < height) ?
					ds_tex_texel(rgba + (sx + sy * width) * 4, type) :
					0;
			}
		}
	}
	uint32_t pal_count = 0;
	uint8_t* blob = ds_tex_compress(texels, DS_TILE_SIZE,
									DS_TILE_SIZE * count, &pal_count);
	free(texels);
	if(!blob)
		return;

	size_t blocks = texel_count / 16;
	size_t pal_bytes = pal_count * 2 < 16 ? 16 : pal_count * 2;
	uint32_t off, pal;
	if(!ds_arena_alloc(&ds_arena_slot0, blocks * 4, &off)) {
		free(blob);
		return;
	}
	if(!ds_arena_alloc(&ds_arena_palette, pal_bytes, &pal)) {
		ds_arena_free(&ds_arena_slot0, off);
		free(blob);
		return;
	}
	ds_vram_write(off, blob, blocks * 4);
	ds_vram_write(DS_SLOT_SIZE + off / 2, blob + blocks * 4, blocks * 2);
	if(pal_count)
		ds_palette_write(pal, (const uint16_t*)(blob + blocks * 6), pal_count);
	free(blob);

	ds_tiles_vram = off;
	ds_tiles_pal = pal;
	ds_tile_columns = columns;
	ds_tile_stride = stride;
	ds_tile_padding = padding;
	ds_tile_count = count;
}

bool tex_ds_tiles_ready(void) {
	return ds_tile_count > 0;
}

uint32_t tex_ds_tiles_palette(void) {
	return ds_tiles_pal >> 4;
}

bool tex_ds_block_tile(uint16_t atlas_x, uint16_t atlas_y, uint32_t* param,
					   uint16_t* origin_x, uint16_t* origin_y) {
	if(!ds_tile_count || atlas_x < ds_tile_padding
	   || atlas_y < ds_tile_padding)
		return false;
	int col = (atlas_x - ds_tile_padding) / ds_tile_stride;
	int row = (atlas_y - ds_tile_padding) / ds_tile_stride;
	int tile = row * ds_tile_columns + col;
	if(col >= ds_tile_columns || tile >= ds_tile_count)
		return false;
	uint32_t addr = ds_tiles_vram + (uint32_t)tile * DS_TILE_BYTES;
	*param = ((addr >> 3) & 0xFFFF) | BIT(16) | BIT(17)
		| ((uint32_t)TEXTURE_SIZE_16 << 20) | ((uint32_t)TEXTURE_SIZE_16 << 23)
		| ((uint32_t)GL_COMPRESSED << 26);
	*origin_x = (uint16_t)(col * ds_tile_stride + ds_tile_padding);
	*origin_y = (uint16_t)(row * ds_tile_stride + ds_tile_padding);
	return true;
}

void tex_gfx_load(struct tex_gfx* tex, void* img, size_t width, size_t height,
				  enum tex_format type, bool linear) {
	assert(tex && img && width > 0 && height > 0);
	(void)linear;

	const uint8_t* rgba = img;
	if(tex == &texture_terrain)
		ds_tiles_build(rgba, width, height, type);
	int max = DS_TEX_MAX_DEFAULT;
	if(type == TEX_FMT_RGB16)
		max = DS_TEX_MAX_BG;
	else if(tex == &texture_terrain || tex == &texture_font)
		max = DS_TEX_MAX;
	int pw = ds_tex_pow2(width, max);
	int ph = ds_tex_pow2(height, max);
	uint16_t* texels = malloc(pw * ph * sizeof(uint16_t));

	if(!texels) {
		free(img);
		return;
	}

	for(int y = 0; y < ph; y++) {
		size_t sy = (size_t)y * height / ph;
		for(int x = 0; x < pw; x++) {
			size_t sx = (size_t)x * width / pw;
			texels[x + y * pw] = ds_tex_texel(rgba + (sx + sy * width) * 4, type);
		}
	}

	ds_tex_vram_free(tex);
	free(tex->ds_texels);
	free(tex->ds_comp);
	tex->ds_texels = NULL;
	tex->ds_comp = NULL;
	tex->ds_width = pw;
	tex->ds_height = ph;
	tex->ds_last_used = 0;

	/* keep the compressed copy only, the direct texels are the fallback */
	tex->ds_comp = ds_tex_compress(texels, pw, ph, &tex->ds_comp_palette);
	if(tex->ds_comp)
		free(texels);
	else
		tex->ds_texels = texels;
	ds_tex_register(tex);

	if(tex->data)
		free(tex->data);
	tex->data = (type == TEX_FMT_I8 || type == TEX_FMT_IA4) ?
		ds_tex_lookup_copy(rgba, width, height, type) :
		NULL;

	tex->fmt = type;
	tex->width = width;
	tex->height = height;

	free(img);
}

void tex_gfx_unload(struct tex_gfx* tex) {
	assert(tex);
	ds_tex_vram_free(tex);
	if(tex->ds_registered) {
		for(size_t k = 0; k < ds_tex_cache_count; k++) {
			if(ds_tex_cache[k] == tex) {
				ds_tex_cache[k] = ds_tex_cache[--ds_tex_cache_count];
				break;
			}
		}
	}
	free(tex->ds_texels);
	free(tex->ds_comp);
	free(tex->data);
	memset(tex, 0, sizeof(*tex));
}

void tex_gfx_wrap_mode(struct tex_gfx* tex, bool repeat) {
	assert(tex);

	tex->ds_repeat = repeat;
	if(tex->name)
		tex->ds_param = ds_tex_param(tex, tex->ds_comp ? GL_COMPRESSED : GL_RGBA);
}

void tex_gfx_bind(struct tex_gfx* tex, int slot) {
	assert(tex);
	(void)slot; /* the DS has a single texture unit */
	tex_ds_bind(tex);
}

void tex_gfx_lookup(struct tex_gfx* tex, int x, int y, uint8_t* color) {
	assert(tex && color);

	if(!tex->data) {
		color[0] = color[1] = color[2] = color[3] = 0;
		return;
	}

	x = ((unsigned int)x) % tex->width;
	y = ((unsigned int)y) % tex->height;
	size_t idx = x + y * tex->width;

	switch(tex->fmt) {
		case TEX_FMT_IA4:
			color[0] = color[1] = color[2] = tex->data[idx * 2];
			color[3] = tex->data[idx * 2 + 1];
			break;
		case TEX_FMT_I8:
			color[0] = color[1] = color[2] = color[3] = tex->data[idx];
			break;
		default: assert(false);
	}
}
