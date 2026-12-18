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

/* Nintendo DS graphics backend (libnds videoGL, main engine 3D).
 *
 * The DS 3D engine differs from GX/OpenGL in ways that this file works around:
 *  - vertices are 4.12 fixed point (range +-8). The shared vertex formats use
 *    int16 with 8 fractional bits (blocks, entities, lines) or 0 fractional
 *    bits (GUI), so the modelview matrix gets an extra scale (16 or 4096) per
 *    draw path. Float vertices are emitted relative to the first vertex of the
 *    batch, scaled down by 16.
 *  - texture coordinates are texels in 12.4 fixed point. Callers pass texel
 *    coordinates of the source image (or of a virtual 256 space), which are
 *    rescaled to the power-of-two VRAM copy (see ds/texture.c). The texture
 *    matrix is applied on the CPU.
 *  - the screen is 256x192. The logical GUI resolution is DS_GUI_W x DS_GUI_H
 *    and is scaled down by the projection.
 *  - there is no way to disable the depth test. In GUI mode every draw call
 *    is moved one step towards the viewer, so later draws stay on top like
 *    with the painter's algorithm GX/GL use there.
 *  - blending is global (src alpha / one minus src alpha); additive, multiply
 *    and invert modes fall back to it. Per-polygon alpha comes from
 *    POLY_ALPHA; textures have 1 bit alpha.
 *  - fog is the hardware depth fog, not the Wii fog texture.
 *  - no scissor, no lines (drawn as degenerate triangles), no framebuffer
 *    read-back, at most 2048 quads per frame.
 *
 * Coordinates handed to gfx_viewport() are logical, top-left based. */

#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <nds.h>

#include "../../graphics/texture_atlas.h"
#include "../../util.h"
#include "../gfx.h"
#include "../texture.h"
#include "../debug_log.h"

#define DS_SCREEN_W 256
#define DS_SCREEN_H 192
#define DS_GUI_W 512
#define DS_GUI_H 384

/* Scale that turns the shared int16 formats into 4.12 fixed point units */
#define DS_SCALE_FRAC8 16.0F   /* 8 fractional bits -> 12 */
#define DS_SCALE_FRAC0 4096.0F /* integer pixels -> 12 */

/* GUI depth mapping. Matrix entries are 20.12 fixed point, so the depth
 * factor of the GUI projection must be a multiple of 1/4096 or it rounds
 * away (a far plane pushed far out gives a factor of 0 and every GUI element
 * ends up at the same depth). One GUI z unit is mapped to exactly one NDC
 * step (1/4096). GUI z values (+-DS_GUI_Z_EXTENT) plus one unit per draw call
 * (up to DS_GUI_LAYER_MAX) are placed at the near end of the depth range,
 * NDC [-1, -1 + (2 * DS_GUI_Z_EXTENT + DS_GUI_LAYER_MAX) / 4096], in front of
 * almost all world geometry. */
#define DS_GUI_Z_EXTENT 256
#define DS_GUI_LAYER_MAX 2048

/* The game uses clockwise front faces (see pc/gfx.c glFrontFace(GL_CW)).
 * Set to 0 if the DS treats clockwise as front as well and the world shows
 * up inside-out. */
#define DS_SWAP_CULL 1

#define DS_POLY_DEPTH_EQUAL (1 << 14)

/* All worker threads (server, mesher, sound loader) run below the main
 * thread and only get the CPU while it waits. Once a frame takes longer than
 * a VBlank there is hardly any waiting left, so the main thread sleeps this
 * long every frame to guarantee the workers a share of the CPU. */
#define DS_WORKER_SLICE_MS 10

/* While the camera stands still and no button is held, only every n-th frame
 * is rendered (water, mobs and the sky keep moving at a lower rate). */
#define DS_IDLE_RENDER_INTERVAL 4
/* While idle the main loop itself slows down as well: instead of the short
 * worker slice it sleeps this long after the VBlank, so the whole loop
 * (input, client update, chunk management) runs at about 20 Hz and the CPU
 * time goes to the server and the chunk mesher. Input still answers within
 * one loop iteration. */
#define DS_IDLE_SLEEP_MS 33

/* The geometry engine stores at most 2048 polygons and 6144 vertices per
 * frame and silently drops everything after that. The world is drawn before
 * the GUI, so without a limit a full view leaves no room for the HUD. 3D
 * draws outside GUI mode are skipped once these limits are reached; the rest
 * is reserved for the GUI. */
#define DS_MAX_VERTICES 6144
#define DS_MAX_POLYGONS 2048
/* Room kept for the GUI: what the GUI used in the previous frame plus a
 * margin (the debug overlay alone takes several hundred quads, one per
 * glyph), at least the minimum. */
#define DS_GUI_RESERVE_MIN_VERTICES 512
#define DS_GUI_RESERVE_MIN_POLYGONS 128
#define DS_GUI_RESERVE_MARGIN_POLYGONS 32
static unsigned ds_gui_reserve_vertices = 1280;
static unsigned ds_gui_reserve_polygons = 320;
/* geometry counters when the GUI started in this frame, -1 = not yet */
static int ds_gui_start_vertices = -1;
static int ds_gui_start_polygons = -1;

/* Geometry RAM usage of the frame being built (0x04000604 polygons,
 * 0x04000606 vertices). Once the RAM has overflowed the counters no longer
 * make sense (more polygons than vertices), which is why the budget below
 * must keep the frame from overflowing in the first place. */
#define DS_VERTEX_COUNT ((unsigned)GFX_VERTEX_RAM_USAGE)
#define DS_POLYGON_COUNT ((unsigned)GFX_POLYGON_RAM_USAGE)

static uint8_t colors[256 * 3];
static rgb colors15[256];
static rgb colors15_hurt[256];
static const rgb* light15 = colors15;
/* change counters of the two light tables, baked into command lists */
static uint32_t ds_light_stamp_normal = 1;
static uint32_t ds_light_stamp_hurt = 1;

static mat4 ds_modelview = GLM_MAT4_IDENTITY_INIT;
/* last perspective projection and whether a flattened copy of it is loaded
 * (see ds_load_modelview) */
static mat4 ds_projection = GLM_MAT4_IDENTITY_INIT;
static bool ds_projection_flat = false;
static bool ds_texmtx_enabled = false;
static mat4 ds_texmtx = GLM_MAT4_IDENTITY_INIT;

static struct tex_gfx* ds_bound_tex = NULL;
static bool ds_texture_enabled = true;
static float ds_texcoord_div_x = 256.0F;
static float ds_texcoord_div_y = 256.0F;

static u32 ds_cull = POLY_CULL_BACK;
static bool ds_fog_enabled = false;
static bool ds_depth_equal = false;
static bool ds_depth_test = true;

static bool ds_gui_mode = false;
static int ds_gui_layer = 0;
/* GUI layer shared by a run of depth tested GUI draws (item icons, the
 * player model in the inventory), -1 outside such a run */
static int ds_gui_depth_layer = -1;
/* rotating polygon ID of translucent sky draws, see ds_apply_polyfmt */
static int ds_sky_poly_id = 1;

/* depth mapping of the last perspective projection, used for the fog table */
static float ds_proj_m22 = -1.0F;
static float ds_proj_m32 = -0.2F;

/* logical viewport (top-left origin), for gfx_depth_range etc. */
static int current_vp_x = 0;
static int current_vp_y = 0;
static int current_vp_w = DS_GUI_W;
static int current_vp_h = DS_GUI_H;

int gfx_width(void) {
	return DS_GUI_W;
}

int gfx_height(void) {
	return DS_GUI_H;
}

int gfx_gui_width(void) {
	return gfx_width();
}

int gfx_gui_height(void) {
	return gfx_height();
}

int gfx_window_width(void) {
	return gfx_width();
}

int gfx_window_height(void) {
	return gfx_height();
}

void gfx_pointer_to_gui(float* x, float* y) {
	/* the touch screen is mapped to GUI space by the input layer */
	(void)x;
	(void)y;
}

void gfx_crosshair(struct tex_gfx* tex, int x, int y, int tx, int ty, int sx,
				   int sy, int width, int height) {
	/* drawn directly by the caller, like on the Wii */
	(void)tex;
	(void)x;
	(void)y;
	(void)tx;
	(void)ty;
	(void)sx;
	(void)sy;
	(void)width;
	(void)height;
}

static void ds_load_matrix(const mat4 m) {
	const float* f = (const float*)m;
	m4x4 out;
	for(int k = 0; k < 16; k++)
		out.m[k] = floattof32(f[k]);
	glLoadMatrix4x4(&out);
}

/* Fixed point copy of ds_modelview * scale(scale), rebuilt only when the
 * modelview matrix or the scale changes. The GUI issues hundreds of draw
 * calls per frame and converting the float matrix for each of them is
 * expensive without an FPU. */
static uint32_t ds_modelview_version = 1;
static struct {
	uint32_t version;
	float scale;
	m4x4 base;
} ds_mv_cache;

/* Loads modelview * translate(offset) * scale(scale). In GUI mode with the
 * depth test disabled, each call is moved one step towards the viewer. */
static void ds_load_modelview(float scale, const float* offset) {
	int layer = 0; /* GUI layer translation along the modelview z axis */

	if(ds_gui_mode && !ds_depth_test) {
		layer = ds_gui_layer;
		if(ds_gui_layer < DS_GUI_LAYER_MAX)
			ds_gui_layer++;
	} else if(ds_gui_mode) {
		/* Depth tested GUI draws (gutil_draw_item) must still cover the GUI
		 * drawn before them, but keep their depth relative to each other:
		 * the whole run shares one layer. */
		if(ds_gui_depth_layer < 0) {
			ds_gui_depth_layer = ds_gui_layer;
			if(ds_gui_layer < DS_GUI_LAYER_MAX)
				ds_gui_layer++;
		}
		layer = ds_gui_depth_layer;
	} else if(!ds_gui_mode && !ds_depth_test && ds_gui_layer > 0) {
		/* 3D drawn without depth test after GUI elements (the menu panorama
		 * after gutil_bg): GX/GL just paint over, here the whole draw is
		 * flattened onto the next GUI layer by making z_clip = c * w_clip.
		 * 3D without depth test before any GUI (the sky) keeps its depth. */
		mat4 p;
		float c = -1.0F
			+ (float)(DS_GUI_Z_EXTENT + DS_GUI_LAYER_MAX - ds_gui_layer)
				/ 4096.0F;
		glm_mat4_copy(ds_projection, p);
		for(int k = 0; k < 4; k++)
			p[k][2] = c * p[k][3];
		glMatrixMode(GL_PROJECTION);
		ds_load_matrix(p);
		ds_projection_flat = true;
		if(ds_gui_layer < DS_GUI_LAYER_MAX)
			ds_gui_layer++;
	} else if(ds_projection_flat && !ds_gui_mode) {
		glMatrixMode(GL_PROJECTION);
		ds_load_matrix(ds_projection);
		ds_projection_flat = false;
	}

	if(offset) {
		/* per call offset (gfx_draw_quads_flt): compute in float */
		mat4 m;
		glm_mat4_copy(ds_modelview, m);
		/* the layer moves along the view axis (eye space), not along the
		 * model's own z axis */
		m[3][2] += (float)layer;
		glm_translate(m, (float*)offset);
		glm_scale_uni(m, scale);
		glMatrixMode(GL_MODELVIEW);
		ds_load_matrix(m);
		return;
	}

	if(ds_mv_cache.version != ds_modelview_version
	   || ds_mv_cache.scale != scale) {
		mat4 m;
		glm_mat4_copy(ds_modelview, m);
		glm_scale_uni(m, scale);
		const float* f = (const float*)m;
		for(int k = 0; k < 16; k++)
			ds_mv_cache.base.m[k] = floattof32(f[k]);
		ds_mv_cache.version = ds_modelview_version;
		ds_mv_cache.scale = scale;
	}

	m4x4 out = ds_mv_cache.base;
	/* T(0, 0, layer) * M * S: the layer moves along the view axis. Along
	 * the model's z axis (M * T) it would be rotated and scaled with the
	 * model: the rotated, z-mirrored block icons in the inventory (scale
	 * -20) were pushed far off screen. */
	out.m[14] += inttof32(layer);

	glMatrixMode(GL_MODELVIEW);
	glLoadMatrix4x4(&out);
}

static void ds_apply_polyfmt(int alpha5) {
	/* 3D drawn without depth test outside the GUI (sky plane, sun, moon,
	 * clouds, stars): GX/GL paint it in submission order. On the DS the depth
	 * test cannot be disabled, so the sun lost against the nearer sky plane.
	 * Translucent polygons do not write depth and are rendered after all
	 * opaque ones in submission order (manual sort): with alpha 30 these
	 * draws overlap each other like on the Wii and are still hidden behind
	 * the terrain. */
	if(!ds_gui_mode && !ds_depth_test && alpha5 == 31)
		alpha5 = 30;

	/* A translucent pixel is not drawn over a translucent pixel with the
	 * same polygon ID. With one ID for everything, the sun vanished on the
	 * translucent sky plane and the clouds cut holes into the translucent
	 * GUI (RAM bar). Sky draws rotate through IDs 1..62, the GUI uses 63,
	 * the world 0. */
	int poly_id = 0;
	if(ds_gui_mode) {
		poly_id = 63;
	} else if(!ds_depth_test) {
		poly_id = ds_sky_poly_id;
		ds_sky_poly_id = ds_sky_poly_id >= 62 ? 1 : ds_sky_poly_id + 1;
	}

	u32 fmt = POLY_ALPHA(alpha5) | POLY_ID(poly_id) | ds_cull
		| POLY_MODULATION;
	if(ds_fog_enabled)
		fmt |= POLY_FOG;
	if(ds_depth_equal)
		fmt |= DS_POLY_DEPTH_EQUAL;
	glPolyFmt(fmt);
}

static void ds_apply_texture(void) {
	/* uploads the texture from RAM to VRAM if it is not resident */
	tex_ds_bind((ds_texture_enabled && ds_bound_tex) ? ds_bound_tex : NULL);
}

/* A display list with block tiles left the last tile's texture and the tile
 * palette set; restore the bound texture for what comes next. */
void gfx_ds_rebind_texture(void) {
	ds_apply_texture();
}

/* 16.16 factor converting a caller texcoord into t16 (texels * 16). */
static int32_t ds_texcoord_factor(bool horizontal) {
	int size = 0;
	if(ds_bound_tex)
		size = horizontal ? ds_bound_tex->ds_width : ds_bound_tex->ds_height;
	float div = horizontal ? ds_texcoord_div_x : ds_texcoord_div_y;
	return (int32_t)((float)size * 16.0F * 65536.0F / div);
}

static inline t16 ds_texcoord_fixed(uint32_t raw, int32_t factor) {
	return (t16)(((int64_t)raw * factor) >> 16);
}

/* Texture coordinates of the indexed vertex path (display lists). */
static void ds_emit_texcoord(uint16_t s, uint16_t t, int32_t fs, int32_t ft) {
	if(!ds_texmtx_enabled) {
		glTexCoord2t16(ds_texcoord_fixed(s, fs), ds_texcoord_fixed(t, ft));
		return;
	}

	float ns = (float)s / ds_texcoord_div_x;
	float nt = (float)t / ds_texcoord_div_y;
	float ms = ds_texmtx[0][0] * ns + ds_texmtx[1][0] * nt + ds_texmtx[3][0];
	float mt = ds_texmtx[0][1] * ns + ds_texmtx[1][1] * nt + ds_texmtx[3][1];
	int w = ds_bound_tex ? ds_bound_tex->ds_width : 0;
	int h = ds_bound_tex ? ds_bound_tex->ds_height : 0;
	glTexCoord2t16(floattot16(ms * w), floattot16(mt * h));
}

static void ds_fog_apply(void);

static int ds_skipped_draws;
/* Screen sync diagnostics for the debug overlay (gfx_ds_sync_stats):
 * waits for a swap that timed out, geometry already counted when a world
 * frame starts, world draw calls skipped by the budget in one frame. */
static unsigned ds_sync_timeouts, ds_sync_start_max, ds_sync_skip_max;
static unsigned ds_frame_skips;
static bool ds_frame_started;
/* at the first skipped world draw of the frame with the most skips:
 * polygons and vertices counted, vertices asked for, GUI reserve
 * (polygons), polygons counted when the chunks started */
static unsigned ds_skip_at_p, ds_skip_at_v, ds_skip_req, ds_skip_res;
static unsigned ds_frame_first[4], ds_chunks_start, ds_frame_chunks_start;
static unsigned ds_shown_detail[5];

void gfx_ds_chunks_begin(void) {
	ds_frame_chunks_start = DS_POLYGON_COUNT;
}

void gfx_ds_sync_detail(unsigned* d) {
	for(int k = 0; k < 5; k++)
		d[k] = ds_shown_detail[k];
}

void gfx_ds_sync_stats(unsigned* timeouts, unsigned* start_polys,
					   unsigned* skipped) {
	/* maxima of the last full second (read every frame by the overlay) */
	static unsigned shown_start, shown_skip;
	static u64 last;
	u64 now = tickGetCount();
	if(now - last >= TICK_FREQ) {
		shown_start = ds_sync_start_max;
		shown_skip = ds_sync_skip_max;
		ds_shown_detail[0] = ds_skip_at_p;
		ds_shown_detail[1] = ds_skip_at_v;
		ds_shown_detail[2] = ds_skip_req;
		ds_shown_detail[3] = ds_skip_res;
		ds_shown_detail[4] = ds_chunks_start;
		ds_sync_start_max = ds_sync_skip_max = 0;
		last = now;
	}
	*timeouts = ds_sync_timeouts;
	*start_polys = shown_start;
	*skipped = shown_skip;
}

/* Frame profile in ticks (TICK_FREQ), summed up between two log lines. */
static u64 ds_prof_cpu;   /* CPU vertex submission (GUI, mobs, sky, ...) */
static u64 ds_prof_dma;   /* command list DMA */
static u64 ds_prof_wait;  /* waiting for VBlank */
static u64 ds_prof_total; /* whole frames */
static unsigned ds_prof_frames;
static unsigned ds_prof_flt_vertices;
u64 gfx_ds_prof_build;    /* command list building, ds/displaylist.c */

/* false if a world draw call of vertex_count quad vertices (0 if unknown)
 * has to be skipped to keep room for the GUI */
static bool ds_world_budget_ok(size_t vertex_count) {
	if(ds_gui_mode)
		return true;
	if(DS_VERTEX_COUNT + vertex_count
		   > DS_MAX_VERTICES - ds_gui_reserve_vertices
	   || DS_POLYGON_COUNT + vertex_count / 4
		   > DS_MAX_POLYGONS - ds_gui_reserve_polygons) {
		ds_skipped_draws++;
		if(!ds_frame_skips) {
			ds_frame_first[0] = DS_POLYGON_COUNT;
			ds_frame_first[1] = DS_VERTEX_COUNT;
			ds_frame_first[2] = (unsigned)vertex_count;
			ds_frame_first[3] = ds_gui_reserve_polygons;
		}
		ds_frame_skips++;
		return false;
	}
	return true;
}

/* Whether a whole chunk with vertex_count vertices still fits into this
 * frame's geometry budget (chunk.c). A chunk that does not fit is skipped
 * as a whole: checked list by list, a chunk could end up half drawn (its
 * dark bottom faces without the top faces). */


bool gfx_ds_world_fits(size_t vertex_count) {
	return ds_world_budget_ok(vertex_count);
}

/* --- packed command lists (ds/displaylist.c) ----------------------------- */

/* Changes whenever the active light table changes visibly. */
uint32_t gfx_ds_light_stamp(void) {
	return (light15 == colors15) ? ds_light_stamp_normal :
								   (0x80000000u | ds_light_stamp_hurt);
}

const uint16_t* gfx_ds_light_table(void) {
	return light15;
}

/* Texture coordinate factors for the bound texture; false if the texture
 * matrix is active (texcoords then depend on per-frame state and cannot be
 * baked). */
bool gfx_ds_list_texcoord_factors(int32_t* fs, int32_t* ft) {
	if(ds_texmtx_enabled)
		return false;
	*fs = ds_texcoord_factor(true);
	*ft = ds_texcoord_factor(false);
	return true;
}

/* Sends a command list (word 0 = length) with vertex_count vertices to the
 * geometry FIFO via DMA. The list must already be flushed from the data
 * cache. */
/* GUI hash pass (see gfx_ds_gui_hash_begin): while active, every draw call
 * feeds its data and the state it is drawn with into a hash; without
 * drawing, the call then returns before touching the GPU. */
static bool ds_hash_active, ds_hash_draw, ds_hash_paused;
static uint32_t ds_hash;

static void ds_hash_bytes(const void* data, size_t len) {
	const uint8_t* p = data;
	uint32_t h = ds_hash;
	for(size_t k = 0; k < len; k++)
		h = (h ^ p[k]) * 16777619u;
	ds_hash = h;
}

static void ds_hash_call(int kind, const void* data, size_t len) {
	ds_hash_bytes(&kind, sizeof(kind));
	ds_hash_bytes(&ds_bound_tex, sizeof(ds_bound_tex));
	/* where the texture is in VRAM: a texture that was not there yet (still
	 * loading) draws differently with the same calls */
	if(ds_bound_tex) {
		ds_hash_bytes(&ds_bound_tex->name, sizeof(ds_bound_tex->name));
		ds_hash_bytes(&ds_bound_tex->ds_param, sizeof(ds_bound_tex->ds_param));
	}
	ds_hash_bytes(ds_modelview, sizeof(mat4));
	ds_hash_bytes(&ds_depth_test, sizeof(ds_depth_test));
	if(data)
		ds_hash_bytes(data, len);
}

/* true: the caller returns without drawing */
#define DS_HASH_SKIP(kind, data, len)                                          \
	(ds_hash_active ?                                                          \
		 ((ds_hash_paused ? (void)0 : ds_hash_call(kind, data, len)),         \
		  !ds_hash_draw) :                                                     \
		 false)

void gfx_ds_gui_hash_pause(bool pause) {
	ds_hash_paused = pause;
}

void gfx_ds_gui_hash_begin(bool draw) {
	ds_hash_active = true;
	ds_hash_paused = false;
	ds_hash_draw = draw;
	ds_hash = 2166136261u;
}

uint32_t gfx_ds_gui_hash_end(void) {
	ds_hash_active = false;
	return ds_hash;
}

void gfx_ds_call_list(const uint32_t* list, size_t vertex_count) {
	if(ds_hash_active) {
		/* the list content stays with its buffer; pointer and size say
		 * which item model is drawn */
		size_t key[2] = {(size_t)list, vertex_count};
		if(DS_HASH_SKIP(1, key, sizeof(key)))
			return;
	}
	if(!list || !list[0] || !ds_world_budget_ok(vertex_count))
		return;

	ds_load_modelview(DS_SCALE_FRAC8, NULL);
	ds_apply_polyfmt(31);

	u64 t0 = tickGetCount();

	/* FIFO DMA must not overlap other DMA transfers */
	while((DMA_CR(0) & DMA_BUSY) || (DMA_CR(1) & DMA_BUSY)
		  || (DMA_CR(2) & DMA_BUSY) || (DMA_CR(3) & DMA_BUSY))
		;

	DMA_SRC(0) = (uint32_t)(list + 1);
	DMA_DEST(0) = (uint32_t)&GFX_FIFO;
	DMA_CR(0) = DMA_FIFO | list[0];
	while(DMA_CR(0) & DMA_BUSY)
		;

	ds_prof_dma += tickGetCount() - t0;
}

/* Called by ds/displaylist.c: 11 byte vertices (pos 3x int16 with 8
 * fractional bits, light index, texcoord 2x uint16). */
void gfx_ds_draw_vertices(const uint8_t* data, size_t vertex_count) {
	if(DS_HASH_SKIP(2, data, data ? vertex_count * 11 : 0))
		return;
	if(!data || vertex_count < 4 || !ds_world_budget_ok(vertex_count))
		return;

	u64 t0 = tickGetCount();
	ds_load_modelview(DS_SCALE_FRAC8, NULL);
	ds_apply_polyfmt(31);

	int32_t fs = ds_texcoord_factor(true);
	int32_t ft = ds_texcoord_factor(false);

	glBegin(GL_QUADS);
	for(size_t k = 0; k < vertex_count; k++, data += 11) {
		int16_t x, y, z;
		uint16_t s, t;
		memcpy(&x, data + 0, 2);
		memcpy(&y, data + 2, 2);
		memcpy(&z, data + 4, 2);
		memcpy(&s, data + 7, 2);
		memcpy(&t, data + 9, 2);

		glColor(light15[data[6]]);
		ds_emit_texcoord(s, t, fs, ft);
		glVertex3v16(x, y, z);
	}
	glEnd();
	ds_prof_cpu += tickGetCount() - t0;
}

#include "screens.c"

void gfx_setup(void) {
	videoSetMode(MODE_0_3D);
	/* textures in A and B only, C and D show the screens (ds/screens.c) */
	vramSetBankA(VRAM_A_TEXTURE_SLOT0);
	vramSetBankB(VRAM_B_TEXTURE_SLOT1);
	/* palettes of the 4x4 compressed textures (platform/ds/texture.c) */
	vramSetBankE(VRAM_E_TEX_PALETTE);
	vramSetBankF(VRAM_F_TEX_PALETTE_SLOT4);
	vramSetBankG(VRAM_G_TEX_PALETTE_SLOT5);

	iprintf(" glInit\n");
	glInit();
	glEnable(GL_TEXTURE_2D);
	glEnable(GL_ALPHA_TEST);
	glEnable(GL_BLEND);
	glEnable(GL_FOG);
	glDisable(GL_ANTIALIAS);
	glAlphaFunc(1);

	gfx_clear_buffers(255, 255, 255);
	glClearPolyID(63);
	glClearDepth(GL_MAX_DEPTH);

	gfx_viewport_reset();
	gfx_fog_color(255, 255, 255);
	/* linear fog ramp, constant: written once */
	for(int k = 0; k < 32; k++)
		glFogDensity(k, k * 127 / 31);
	ds_fog_apply();

	glMatrixMode(GL_TEXTURE);
	glLoadIdentity();
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();

	iprintf(" tex_init\n");
	tex_init();
	gfx_bind_texture(&texture_terrain);
	gfx_ds_screens_init();
	iprintf(" gfx_setup done\n");
}

void gfx_update_light(float daytime, const float* light_lookup) {
	assert(daytime > -GLM_FLT_EPSILON && daytime < 1.0F + GLM_FLT_EPSILON
		   && light_lookup);

	bool changed = false;

	for(int sky = 0; sky < 16; sky++) {
		for(int torch = 0; torch < 16; torch++) {
			uint8_t gray
				= roundf(fmaxf(light_lookup[torch], light_lookup[sky] * daytime)
						 * 255.0F);
			int idx = torch * 16 + sky;
			colors[idx * 3 + 0] = gray;
			colors[idx * 3 + 1] = gray;
			colors[idx * 3 + 2] = gray;
			rgb c = RGB15(gray >> 3, gray >> 3, gray >> 3);
			if(colors15[idx] != c) {
				colors15[idx] = c;
				changed = true;
			}
		}
	}

	/* command lists bake the 15 bit colors; only a visible change of the
	 * table makes them rebuild */
	if(changed)
		ds_light_stamp_normal++;
}

float gfx_lookup_light(uint8_t light) {
	return (float)colors[light * 3] / 255.0F;
}

void gfx_clear_buffers(uint8_t r, uint8_t g, uint8_t b) {
	/* written at the swap of this frame (ds/screens.c) */
	ds_screen_clear_pending = (uint16_t)((r >> 3) | ((g >> 3) << 5)
										 | ((b >> 3) << 10));
}

static bool ds_frame_skipped = false;

bool gfx_ds_skip_frame(bool scene_changed) {
	static unsigned idle_frames = 0;

	/* any held button or a touch counts as activity (menus, digging) */
	bool active = scene_changed || (keysHeld() & (KEY_MASK | KEY_MASK_EXT | KEY_TOUCH));

	if(active) {
		idle_frames = 0;
		ds_frame_skipped = false;
	} else {
		idle_frames++;
		ds_frame_skipped = (idle_frames % DS_IDLE_RENDER_INTERVAL) != 0;
	}

	return ds_frame_skipped;
}

void gfx_finish(bool vsync) {
	(void)vsync;

	/* geometry load every 3 seconds: vertices and polygons of this frame,
	 * world draw calls skipped (budget) since the last line */
	/* m = chunks meshed, b = command lists built, o = command lists out of
	 * memory, all since the last line */
	static ptime_t last_stats;
	static unsigned long last_meshed;
	ptime_t now = time_get();
	if(time_diff_ms(last_stats, now) >= 3000) {
		extern unsigned gfx_ds_lists_built, gfx_ds_lists_no_mem;
		extern volatile unsigned long chunk_mesher_dbg_recv;
		DLOG("gfx v%u p%u s%d m%lu b%u o%u", DS_VERTEX_COUNT,
			 DS_POLYGON_COUNT, ds_skipped_draws,
			 chunk_mesher_dbg_recv - last_meshed, gfx_ds_lists_built,
			 gfx_ds_lists_no_mem);
		{
			/* where the heap goes, in KiB: server chunk columns (pool
			 * slots, never freed), client chunk block buffers (pool slots,
			 * never freed), command lists, raw vertices, free heap */
			extern size_t gfx_ds_cmd_bytes, gfx_ds_raw_bytes;
			int server_world_chunk_pool_allocated(void);
			int client_chunk_pool_slots(void);
			unsigned free_kib, total_kib;
			debug_log_heap_free(&free_kib, &total_kib);
			DLOG("mem sv%u cl%u dl%u rw%u fr%u/%u",
				 (unsigned)server_world_chunk_pool_allocated()
					 * (16 * 16 * 128 * 5 / 2 + 256) / 1024,
				 (unsigned)client_chunk_pool_slots() * (16 * 16 * 16 * 5 / 2)
					 / 1024,
				 (unsigned)(gfx_ds_cmd_bytes / 1024),
				 (unsigned)(gfx_ds_raw_bytes / 1024), free_kib, total_kib);
		}
		if(ds_prof_frames > 0) {
			/* average milliseconds per frame: f frame, w vblank wait,
			 * c CPU drawing, d list DMA, b list build; fv float vertices
			 * per frame (mobs, sky) */
#define DS_PROF_MS(t) ((unsigned)((t) * 1000 / TICK_FREQ / ds_prof_frames))
			DLOG("ms f%u w%u c%u d%u b%u fv%u", DS_PROF_MS(ds_prof_total),
				 DS_PROF_MS(ds_prof_wait), DS_PROF_MS(ds_prof_cpu),
				 DS_PROF_MS(ds_prof_dma), DS_PROF_MS(gfx_ds_prof_build),
				 ds_prof_flt_vertices / ds_prof_frames);
#undef DS_PROF_MS
		}
		ds_prof_cpu = ds_prof_dma = ds_prof_wait = ds_prof_total = 0;
		gfx_ds_prof_build = 0;
		ds_prof_frames = 0;
		ds_prof_flt_vertices = 0;
		ds_skipped_draws = 0;
		gfx_ds_lists_built = 0;
		gfx_ds_lists_no_mem = 0;
		last_meshed = chunk_mesher_dbg_recv;
		last_stats = now;
	}

	/* skipped frame: no geometry was sent, without a flush the hardware
	 * keeps showing the previous frame. The GUI start must still be reset:
	 * the change check of the bottom screen switches to the GUI in skipped
	 * frames too, and a start kept from such a frame made the next world
	 * frame count all its geometry as GUI (the reserve grew to the size of
	 * the world, the frame after it lost most chunks). */
	if(ds_frame_skipped) {
		ds_gui_start_vertices = -1;
		ds_gui_start_polygons = -1;
		ds_frame_skips = 0;
		ds_frame_started = false;
		return;
	}

	/* adapt the GUI reserve to what the GUI used in this frame; counters
	 * of an overflowed frame are meaningless, keep the reserve then */
	if(ds_gui_start_polygons >= 0 && !ds_screen_pending_gui) {
		/* (a bottom screen frame is all GUI and no measure for the world
		 * frames) */
		int polys = (int)DS_POLYGON_COUNT - ds_gui_start_polygons;
		int verts = (int)DS_VERTEX_COUNT - ds_gui_start_vertices;
		bool overflow = DS_POLYGON_COUNT >= DS_MAX_POLYGONS
			|| DS_VERTEX_COUNT >= DS_MAX_VERTICES
			|| DS_VERTEX_COUNT < DS_POLYGON_COUNT * 3;
		if(overflow) {
			/* the GUI did not fit: grow the reserve */
			if(ds_gui_reserve_polygons < DS_MAX_POLYGONS / 2) {
				ds_gui_reserve_polygons += 64;
				ds_gui_reserve_vertices += 256;
			}
		} else if(polys >= 0 && verts >= 0) {
			unsigned rp = (unsigned)polys + DS_GUI_RESERVE_MARGIN_POLYGONS;
			unsigned rv = (unsigned)verts + DS_GUI_RESERVE_MARGIN_POLYGONS * 4;
			ds_gui_reserve_polygons = rp > DS_GUI_RESERVE_MIN_POLYGONS ?
				rp : DS_GUI_RESERVE_MIN_POLYGONS;
			ds_gui_reserve_vertices = rv > DS_GUI_RESERVE_MIN_VERTICES ?
				rv : DS_GUI_RESERVE_MIN_VERTICES;
		}
	}
	ds_gui_start_vertices = -1;
	ds_gui_start_polygons = -1;

	/* manual sort: translucent polygons keep submission order (GUI) */
	if(ds_frame_skips > ds_sync_skip_max) {
		ds_sync_skip_max = ds_frame_skips;
		ds_skip_at_p = ds_frame_first[0];
		ds_skip_at_v = ds_frame_first[1];
		ds_skip_req = ds_frame_first[2];
		ds_skip_res = ds_frame_first[3];
		ds_chunks_start = ds_frame_chunks_start;
	}
	ds_frame_skips = 0;
	ds_frame_started = false;

	/* before the flush: the VBlank of the swap may come right after it */
	ds_screens_flushed();
	glFlush(GL_TRANS_MANUALSORT);
}

void gfx_flip_buffers(float* gpu_wait, float* vsync_wait) {
	ptime_t start = time_get();
	u64 wait_start = tickGetCount();
	swiWaitForVBlank();
	/* After a heavy frame the geometry engine finishes after this VBlank and
	 * swaps one VBlank later. Until then the RAM counters still hold the old
	 * frame (nothing of the new one is sent yet, so any count is old): the
	 * world budget would see a nearly full frame. Waiting gives the time to
	 * the other threads, the old frame stays on screen meanwhile anyway. */
	for(int k = 0; k < 2 && (DS_VERTEX_COUNT || DS_POLYGON_COUNT); k++)
		swiWaitForVBlank();
	/* No geometry of the next frame before the VBlank interrupt has taken
	 * the swap of this one (ds/screens.c): commands sent earlier run right
	 * at the swap, the interrupt would see the engine busy and miss it, and
	 * the screens would show the frames with the wrong type and clear
	 * color. */
	for(int k = 0; k < 8 && ds_screen_swap_pending; k++)
		swiWaitForVBlank();
	if(ds_screen_swap_pending)
		ds_sync_timeouts++;

	/* VBlank just started: the next frame is not being rendered yet */
	ds_fog_apply();
	threadSleep((ds_frame_skipped ? DS_IDLE_SLEEP_MS : DS_WORKER_SLICE_MS)
				* 1000);
	u64 now_ticks = tickGetCount();
	ds_prof_wait += now_ticks - wait_start;

	static u64 last_flip;
	if(last_flip) {
		ds_prof_total += now_ticks - last_flip;
		ds_prof_frames++;
	}
	last_flip = now_ticks;

	ds_gui_layer = 0;
	ds_gui_depth_layer = -1;
	tex_ds_next_frame();

	if(vsync_wait)
		*vsync_wait = time_diff_s(start, time_get());
	if(gpu_wait)
		*gpu_wait = 0.0F;
}

void gfx_bind_texture(struct tex_gfx* tex) {
	assert(tex);
	ds_bound_tex = tex;
	ds_texcoord_div_x = tex->width > 0 ? (float)tex->width : 256.0F;
	ds_texcoord_div_y = tex->height > 0 ? (float)tex->height : 256.0F;
	ds_apply_texture();
}

void gfx_set_block_atlas_size(size_t atlas_size) {
	/* block texcoords are texels of the bound atlas; nothing to do */
	(void)atlas_size;
}

void gfx_bind_texture_virtual(struct tex_gfx* tex) {
	assert(tex);
	ds_bound_tex = tex;
	ds_texcoord_div_x = 256.0F;
	ds_texcoord_div_y = 256.0F;
	ds_apply_texture();
}

void gfx_bind_texture_pixels(struct tex_gfx* tex) {
	gfx_bind_texture(tex);
}

/* The 3D engine output cannot be read back without display capture; return
 * the size and a black image. */
void gfx_copy_framebuffer(uint8_t* dest, size_t* width, size_t* height) {
	assert(width && height);
	*width = DS_SCREEN_W;
	*height = DS_SCREEN_H;
	if(dest)
		memset(dest, 0, DS_SCREEN_W * DS_SCREEN_H * 4);
}

void gfx_copy_world_framebuffer(uint8_t* dest, size_t* width, size_t* height) {
	gfx_copy_framebuffer(dest, width, height);
}

void gfx_begin_panorama_capture(int size) {
	(void)size;
}

void gfx_end_panorama_capture(void) {
}

void gfx_mode_world(void) {
	if(!ds_frame_started) {
		ds_frame_started = true;
		if(DS_POLYGON_COUNT > ds_sync_start_max)
			ds_sync_start_max = DS_POLYGON_COUNT;
	}
	ds_gui_mode = false;
	gfx_matrix_texture(false, NULL);
	gfx_write_buffers(true, true, true);
}

/* Loads an orthographic GUI projection with the DS depth mapping (see
 * DS_GUI_Z_EXTENT) and enables the per draw call layering. */
static void ds_load_gui_projection(mat4 ortho) {
	mat4 proj;
	glm_mat4_copy(ortho, proj);
	/* z_ndc = -z / 4096 + bias: larger z (later draw calls) is nearer, the
	 * nearest possible z maps to NDC -1 */
	proj[2][2] = -1.0F / 4096.0F;
	proj[3][2] = -1.0F + (float)(DS_GUI_Z_EXTENT + DS_GUI_LAYER_MAX) / 4096.0F;
	glMatrixMode(GL_PROJECTION);
	ds_load_matrix(proj);
	ds_projection_flat = false;
	ds_gui_mode = true;
	ds_gui_depth_layer = -1;

	if(ds_gui_start_polygons < 0) {
		ds_gui_start_vertices = DS_VERTEX_COUNT;
		ds_gui_start_polygons = DS_POLYGON_COUNT;
	}
}

static void ds_gui_projection(float width, float height) {
	mat4 proj;
	glm_ortho(0.0F, width, height, 0.0F, -1.0F, 1.0F, proj);
	ds_load_gui_projection(proj);
	gfx_matrix_modelview(GLM_MAT4_IDENTITY);
}

void gfx_mode_gui(void) {
	gfx_fog(false);
	ds_gui_projection(gfx_width(), gfx_height());
	gfx_lighting(false);
	gfx_blending(MODE_BLEND);
	gfx_alpha_test(true);
	gfx_write_buffers(true, false, false);
}

void gfx_mode_gui_viewport(uint32_t width, uint32_t height) {
	gfx_fog(false);
	ds_gui_projection(width, height);
	gfx_lighting(false);
	gfx_blending(MODE_BLEND);
	gfx_alpha_test(true);
	gfx_write_buffers(true, false, false);
}

static int ds_clamp(int v, int lo, int hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}

void gfx_viewport(int32_t x, int32_t y, int32_t width, int32_t height) {
	current_vp_x = x;
	current_vp_y = y;
	current_vp_w = width;
	current_vp_h = height;

	/* logical top-left -> physical, then to the DS convention: bottom-left
	 * origin and inclusive corners. Off-screen parts are clamped, which
	 * squeezes the split-screen cover viewport instead of cropping it. */
	int px0 = x * DS_SCREEN_W / DS_GUI_W;
	int py0 = y * DS_SCREEN_H / DS_GUI_H;
	int px1 = (x + width) * DS_SCREEN_W / DS_GUI_W - 1;
	int py1 = (y + height) * DS_SCREEN_H / DS_GUI_H - 1;

	px0 = ds_clamp(px0, 0, DS_SCREEN_W - 1);
	px1 = ds_clamp(px1, 0, DS_SCREEN_W - 1);
	py0 = ds_clamp(py0, 0, DS_SCREEN_H - 1);
	py1 = ds_clamp(py1, 0, DS_SCREEN_H - 1);

	glViewport(px0, DS_SCREEN_H - 1 - py1, px1, DS_SCREEN_H - 1 - py0);
}

void gfx_viewport_reset(void) {
	gfx_viewport(0, 0, DS_GUI_W, DS_GUI_H);
}

void gfx_matrix_projection(mat4 proj, bool is_perspective) {
	assert(proj);

	if(!is_perspective) {
		/* the only orthographic projections are GUI ones (gutil_bg restores
		 * the GUI after drawing the panorama); they need the DS GUI depth
		 * mapping, the generic one collapses all GUI layers */
		ds_load_gui_projection(proj);
		return;
	}

	ds_proj_m22 = proj[2][2];
	ds_proj_m32 = proj[3][2];
	glm_mat4_copy(proj, ds_projection);
	ds_projection_flat = false;

	ds_gui_mode = false;
	glMatrixMode(GL_PROJECTION);
	ds_load_matrix(proj);
}

void gfx_matrix_modelview(mat4 mv) {
	assert(mv);
	glm_mat4_copy(mv, ds_modelview);
	ds_modelview_version++;
}

void gfx_matrix_texture(bool enable, mat4 tex) {
	ds_texmtx_enabled = enable;
	if(enable) {
		assert(tex);
		glm_mat4_copy(tex, ds_texmtx);
	}
}

/* Fog registers (shift, offset, color) take effect immediately, while the
 * rendering engine is drawing the previous frame line by line; changing them
 * mid-frame (the game sets the fog for every chunk) made the fog flicker.
 * The values are collected here and written once per frame at the start of
 * the VBlank, before the next frame is rendered (ds_fog_apply). */
static struct {
	int shift, offset;
	uint8_t r, g, b;
} ds_fog_pending = {10, 0, 31, 31, 31}, ds_fog_applied = {-1, -1, 0, 0, 0};

static void ds_fog_apply(void) {
	if(ds_fog_pending.shift != ds_fog_applied.shift
	   || ds_fog_pending.offset != ds_fog_applied.offset) {
		glFogShift(ds_fog_pending.shift);
		glFogOffset(ds_fog_pending.offset);
	}
	if(ds_fog_pending.r != ds_fog_applied.r
	   || ds_fog_pending.g != ds_fog_applied.g
	   || ds_fog_pending.b != ds_fog_applied.b)
		glFogColor(ds_fog_pending.r, ds_fog_pending.g, ds_fog_pending.b, 31);
	ds_fog_applied = ds_fog_pending;
}

void gfx_fog_color(uint8_t r, uint8_t g, uint8_t b) {
	ds_fog_pending.r = r >> 3;
	ds_fog_pending.g = g >> 3;
	ds_fog_pending.b = b >> 3;
}

/* Depth buffer value (0..0x7FFF) of a point at eye distance d. */
static int ds_depth_at(float d) {
	if(d < 0.01F)
		d = 0.01F;
	float ndc = -ds_proj_m22 + ds_proj_m32 / d;
	float depth = (ndc * 0.5F + 0.5F) * (float)GL_MAX_DEPTH;
	return ds_clamp((int)depth, 0, GL_MAX_DEPTH);
}

void gfx_fog_pos(float dx, float dz, float distance) {
	assert(distance > 0);
	(void)dx;
	(void)dz;

	/* fade from 60 % to 100 % of the view distance */
	int start = ds_depth_at(distance * 0.6F);
	int end = ds_depth_at(distance);
	int range = end - start;
	if(range < 32)
		range = 32;

	/* each of the 32 table entries covers 0x400 >> shift depth units */
	int shift = 10;
	while(shift > 0 && (0x400 >> shift) * 32 < range)
		shift--;

	ds_fog_pending.shift = shift;
	ds_fog_pending.offset = start;
}

void gfx_fog(bool enable) {
	ds_fog_enabled = enable;
}

void gfx_blending(enum gfx_blend mode) {
	/* blending is a global switch on the DS; all modes map to alpha blend */
	(void)mode;
}

void gfx_alpha_test(bool enable) {
	/* global as well; stays enabled (threshold 1) */
	(void)enable;
}

void gfx_write_buffers(bool color, bool depth, bool depth_test) {
	(void)color;
	(void)depth;
	if(!depth_test)
		ds_gui_depth_layer = -1; /* ends a run of depth tested GUI draws */
	ds_depth_test = depth_test;
}

void gfx_depth_range(float depth_near, float depth_far) {
	(void)depth_near;
	(void)depth_far;
}

void gfx_depth_func(enum depth_func func) {
	ds_depth_equal = (func == MODE_EQUAL);
}

void gfx_texture(bool enable) {
	ds_texture_enabled = enable;
	ds_apply_texture();
}

void gfx_lighting(bool enable) {
	/* the vertex format decides: display lists use the light table, the
	 * gfx_draw_* functions use direct colours */
	(void)enable;
}

void gfx_hurt_flash(float amount) {
	if(amount <= 0.0F) {
		light15 = colors15;
		return;
	}

	if(amount > 1.0F)
		amount = 1.0F;

	bool changed = false;

	/* same light table, pushed towards red */
	for(int k = 0; k < 256; k++) {
		int gray = colors[k * 3];
		int r = gray + (int)(amount * 110.0F);
		int gb = (int)(gray * (1.0F - amount * 0.75F));
		rgb c = RGB15((r > 255 ? 255 : r) >> 3, gb >> 3, gb >> 3);
		if(colors15_hurt[k] != c) {
			colors15_hurt[k] = c;
			changed = true;
		}
	}

	if(changed)
		ds_light_stamp_hurt++;
	light15 = colors15_hurt;
}

void gfx_cull_func(enum cull_func func) {
	switch(func) {
		case MODE_NONE: ds_cull = POLY_CULL_NONE; break;
		case MODE_BACK:
			ds_cull = DS_SWAP_CULL ? POLY_CULL_FRONT : POLY_CULL_BACK;
			break;
		case MODE_FRONT:
			ds_cull = DS_SWAP_CULL ? POLY_CULL_BACK : POLY_CULL_FRONT;
			break;
	}
}

void gfx_scissor(bool enable, uint32_t x, uint32_t y, uint32_t width,
				 uint32_t height) {
	/* no scissor on the DS; split-screen strips rely on the viewport */
	(void)enable;
	(void)x;
	(void)y;
	(void)width;
	(void)height;
}

void gfx_draw_lines(size_t vertex_count, const int16_t* vertices,
					const uint8_t* colors) {
	assert(vertices && colors);
	if(ds_hash_active) {
		if(!ds_hash_paused)
			ds_hash_bytes(colors, vertex_count * 4);
		if(DS_HASH_SKIP(3, vertices, vertex_count * 6))
			return;
	}

	ds_load_modelview(DS_SCALE_FRAC8, NULL);
	ds_apply_polyfmt(31);
	tex_ds_bind(NULL);

	/* a triangle with two equal vertices is rendered as a line */
	glBegin(GL_TRIANGLES);
	for(size_t k = 0; k + 1 < vertex_count; k += 2) {
		const int16_t* a = vertices + k * 3;
		const int16_t* b = vertices + (k + 1) * 3;
		glColor3b(colors[k * 4 + 0], colors[k * 4 + 1], colors[k * 4 + 2]);
		glVertex3v16(a[0], a[1], a[2]);
		glColor3b(colors[k * 4 + 4], colors[k * 4 + 5], colors[k * 4 + 6]);
		glVertex3v16(b[0], b[1], b[2]);
		glVertex3v16(b[0], b[1], b[2]);
	}
	glEnd();

	ds_apply_texture();
}

void gfx_draw_quads(size_t vertex_count, const int16_t* vertices,
					const uint8_t* colors, const uint16_t* texcoords) {
	assert(vertices && colors && texcoords);
	/* no pointer on the DS: the stylus touches the GUI directly */
	if(ds_bound_tex == &texture_pointer)
		return;
	if(ds_hash_active) {
		if(!ds_hash_paused) {
			ds_hash_bytes(colors, vertex_count * 4);
			ds_hash_bytes(texcoords, vertex_count * 4);
		}
		if(DS_HASH_SKIP(4, vertices, vertex_count * 6))
			return;
	}

	if(!ds_world_budget_ok(vertex_count))
		return;

	u64 t0 = tickGetCount();
	ds_load_modelview(DS_SCALE_FRAC0, NULL);

	int32_t fs = ds_texcoord_factor(true);
	int32_t ft = ds_texcoord_factor(false);
	int alpha_cur = -1;

	for(size_t q = 0; q + 3 < vertex_count; q += 4) {
		/* polygon alpha comes from the first vertex; 0 would mean wireframe */
		int alpha = colors[q * 4 + 3] >> 3;
		if(alpha == 0)
			continue;

		if(alpha != alpha_cur) {
			if(alpha_cur >= 0)
				glEnd();
			ds_apply_polyfmt(alpha);
			glBegin(GL_QUADS);
			alpha_cur = alpha;
		}

		for(size_t k = q; k < q + 4; k++) {
			glColor3b(colors[k * 4 + 0], colors[k * 4 + 1], colors[k * 4 + 2]);
			glTexCoord2t16(ds_texcoord_fixed(texcoords[k * 2 + 0], fs),
						   ds_texcoord_fixed(texcoords[k * 2 + 1], ft));
			glVertex3v16(vertices[k * 3 + 0], vertices[k * 3 + 1],
						 vertices[k * 3 + 2]);
		}
	}

	if(alpha_cur >= 0)
		glEnd();
	ds_prof_cpu += tickGetCount() - t0;
}

void gfx_draw_quads_flt(size_t vertex_count, const float* vertices,
						const uint8_t* colors, const float* texcoords) {
	assert(vertices && colors && texcoords);
	/* no pointer on the DS: the stylus touches the GUI directly */
	if(ds_bound_tex == &texture_pointer)
		return;
	if(ds_hash_active) {
		if(!ds_hash_paused) {
			ds_hash_bytes(colors, vertex_count * 4);
			ds_hash_bytes(texcoords, vertex_count * 8);
		}
		if(DS_HASH_SKIP(5, vertices, vertex_count * 12))
			return;
	}

	if(vertex_count < 4)
		return;

	u64 t0 = tickGetCount();
	ds_prof_flt_vertices += vertex_count;

	/* emit relative to the center of the bounding box so world-space
	 * positions fit into the +-8 range of v16 (after dividing by 16: +-128
	 * units around the center); batched draws like the star sphere span
	 * more than 128 units from their first vertex */
	vec3 lo = {vertices[0], vertices[1], vertices[2]};
	vec3 hi = {vertices[0], vertices[1], vertices[2]};
	for(size_t k = 1; k < vertex_count; k++) {
		for(int a = 0; a < 3; a++) {
			float v = vertices[k * 3 + a];
			if(v < lo[a])
				lo[a] = v;
			if(v > hi[a])
				hi[a] = v;
		}
	}
	vec3 origin = {(lo[0] + hi[0]) * 0.5F, (lo[1] + hi[1]) * 0.5F,
				   (lo[2] + hi[2]) * 0.5F};
	ds_load_modelview(DS_SCALE_FRAC8, origin);

	int w = ds_bound_tex ? ds_bound_tex->ds_width : 0;
	int h = ds_bound_tex ? ds_bound_tex->ds_height : 0;
	int alpha_cur = -1;

	for(size_t q = 0; q + 3 < vertex_count; q += 4) {
		int alpha = colors[q * 4 + 3] >> 3;
		if(alpha == 0)
			continue;

		if(alpha != alpha_cur) {
			if(alpha_cur >= 0)
				glEnd();
			ds_apply_polyfmt(alpha);
			glBegin(GL_QUADS);
			alpha_cur = alpha;
		}

		for(size_t k = q; k < q + 4; k++) {
			glColor3b(colors[k * 4 + 0], colors[k * 4 + 1], colors[k * 4 + 2]);
			glTexCoord2t16(floattot16(texcoords[k * 2 + 0] * w),
						   floattot16(texcoords[k * 2 + 1] * h));
			glVertex3v16(
				floattov16((vertices[k * 3 + 0] - origin[0]) / DS_SCALE_FRAC8),
				floattov16((vertices[k * 3 + 1] - origin[1]) / DS_SCALE_FRAC8),
				floattov16((vertices[k * 3 + 2] - origin[2]) / DS_SCALE_FRAC8));
		}
	}

	if(alpha_cur >= 0)
		glEnd();
	ds_prof_cpu += tickGetCount() - t0;
}

void gfx_apply_render_scale(int pct) {
	(void)pct;
}
