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

/* all textures that own a RAM copy, candidates for upload/eviction */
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

static void ds_tex_vram_free(struct tex_gfx* tex) {
	if(tex->name)
		glDeleteTextures(1, &tex->name);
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

/* TEXTURE_SIZE_8 == 0, each step doubles the size. */
static int ds_tex_size_enum(int size) {
	int e = TEXTURE_SIZE_8;
	while((8 << e) < size)
		e++;
	return e;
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

static int ds_tex_upload(struct tex_gfx* tex, const uint16_t* texels) {
	for(;;) {
		int name = 0;
		if(glGenTextures(1, &name)) {
			glBindTexture(0, name);
			if(glTexImage2D(0, 0, GL_RGBA, ds_tex_size_enum(tex->ds_width),
							ds_tex_size_enum(tex->ds_height), 0, TEXGEN_OFF,
							texels)) {
				glTexParameter(0, tex->ds_repeat ?
								   (GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T) :
								   0);
				return name;
			}
			glDeleteTextures(1, &name);
		}

		if(!ds_tex_evict_one(tex))
			return 0;
	}
}

/* Texture cache files, relative to the game directory. */
#define DS_TEX_STREAM_DIR "dscache"

/* Reads the texels of a streamed texture back from its cache file and
 * uploads them. The buffer only lives during the upload (glTexImage2D
 * copies synchronously). */
static int ds_tex_upload_streamed(struct tex_gfx* tex) {
	size_t size = (size_t)tex->ds_width * tex->ds_height * sizeof(uint16_t);
	uint16_t* texels = malloc(size);
	if(!texels)
		return 0;

	int name = 0;
	FILE* f = fopen(tex->ds_stream_file, "rb");
	if(f) {
		if(fread(texels, 1, size, f) == size) {
			DC_FlushRange(texels, size);
			name = ds_tex_upload(tex, texels);
		}
		fclose(f);
	}

	free(texels);
	return name;
}

int tex_ds_vram_name(struct tex_gfx* tex) {
	if(!tex)
		return 0;

	tex->ds_last_used = ds_tex_frame;

	if(!tex->name) {
		if(tex->ds_texels)
			tex->name = ds_tex_upload(tex, tex->ds_texels);
		else if(tex->ds_stream_file && ds_tex_frame >= tex->ds_retry_frame) {
			tex->name = ds_tex_upload_streamed(tex);
			/* no SD card read every frame while VRAM stays full */
			if(!tex->name)
				tex->ds_retry_frame = ds_tex_frame + 30;
		}
	}

	return tex->name;
}

static void ds_tex_stream(struct tex_gfx* tex, size_t index) {
	if(!tex->ds_texels)
		return;

	char path[32];
	snprintf(path, sizeof(path), DS_TEX_STREAM_DIR "/tex%03u.bin",
			 (unsigned)index);

	size_t size = (size_t)tex->ds_width * tex->ds_height * sizeof(uint16_t);
	FILE* f = fopen(path, "wb");
	if(!f)
		return;
	bool ok = fwrite(tex->ds_texels, 1, size, f) == size;
	ok = (fclose(f) == 0) && ok;

	char* file = ok ? strdup(path) : NULL;
	if(!file) {
		remove(path);
		return;
	}

	free(tex->ds_stream_file);
	tex->ds_stream_file = file;
	free(tex->ds_texels);
	tex->ds_texels = NULL;
}

/* Textures that are not drawn every frame but are needed at once when they
 * are (the inventory screens, the hotbar) keep their RAM copy: re-reading
 * one from the SD card after a VRAM eviction needs a temporary buffer and
 * the card. When that failed (low or fragmented heap, card busy with the
 * world) the texture stayed missing and was only retried 30 frames later:
 * the inventory turned white. Re-uploading from RAM cannot fail. The block
 * atlas and the font are drawn every frame in game and therefore never
 * evicted there; keeping them as well cost 160 KiB of the scarce heap. */
static bool ds_tex_keep_in_ram(const struct tex_gfx* tex) {
	return tex == &texture_items || tex == &texture_gui2
		|| tex == &texture_gui_inventory
		|| tex == &texture_gui_creative_inventory
		|| tex == &texture_gui_crafting || tex == &texture_gui_chest
		|| tex == &texture_anim || tex == &texture_fog
		|| tex == &texture_pointer;
}

void tex_ds_stream_all(void) {
	/* rewritten on every start, the texture pack may have changed.
	 * libsysbase's mkdir() does not resolve relative paths against the
	 * working directory: without a device prefix it uses the default device,
	 * which is unset (-1) here, and then indexes devoptab_list[-1]. */
	char dir[160];
	if(!getcwd(dir, sizeof(dir)) || !strchr(dir, ':'))
		return; /* no filesystem mounted, keep all texels in RAM */
	size_t len = strlen(dir);
	snprintf(dir + len, sizeof(dir) - len, "%s" DS_TEX_STREAM_DIR,
			 (len > 0 && dir[len - 1] == '/') ? "" : "/");
	mkdir(dir, 0777);
	for(size_t k = 0; k < ds_tex_cache_count; k++) {
		if(!ds_tex_keep_in_ram(ds_tex_cache[k]))
			ds_tex_stream(ds_tex_cache[k], k);
	}
}

void tex_gfx_load(struct tex_gfx* tex, void* img, size_t width, size_t height,
				  enum tex_format type, bool linear) {
	assert(tex && img && width > 0 && height > 0);
	(void)linear;

	const uint8_t* rgba = img;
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

	/* glTexImage2D copies via DMA, which bypasses the data cache */
	DC_FlushRange(texels, pw * ph * sizeof(uint16_t));

	ds_tex_vram_free(tex);
	if(tex->ds_texels)
		free(tex->ds_texels);
	free(tex->ds_stream_file); /* new texels replace the cached ones */
	tex->ds_stream_file = NULL;
	tex->ds_retry_frame = 0;

	tex->ds_texels = texels;
	tex->ds_width = pw;
	tex->ds_height = ph;
	tex->ds_last_used = 0;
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

void tex_gfx_wrap_mode(struct tex_gfx* tex, bool repeat) {
	assert(tex);

	tex->ds_repeat = repeat;

	if(!tex->name)
		return; /* applied on upload */

	glBindTexture(0, tex->name);
	glTexParameter(0, repeat ? (GL_TEXTURE_WRAP_S | GL_TEXTURE_WRAP_T) : 0);
}

void tex_gfx_bind(struct tex_gfx* tex, int slot) {
	assert(tex);
	(void)slot; /* the DS has a single texture unit */
	glBindTexture(0, tex_ds_vram_name(tex));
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
