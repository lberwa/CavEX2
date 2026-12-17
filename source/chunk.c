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

#include <assert.h>
#include <malloc.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "block/blocks.h"
#include "chunk.h"
#include "game/game_state.h"
#include "platform/gfx.h"
#include "stack.h"
#include "graphics/gfx_settings.h"

#define CHUNK_STREAM_LOG(...) ((void)0)

/* Debug: live client-chunk count (chunk_init minus chunk_destroy). If this
 * climbs while the server chunk count stays flat, client chunks are leaking
 * (blocks + displaylists live in the MEM2 heap on Wii). */
volatile long chunk_live_count = 0;

/* ---- Client-Chunk-Block-Pool ------------------------------------------------
 * Jeder Client-Chunk hat einen FESTEN 10-KB-Block-Puffer (c->blocks). Beim
 * Erkunden wird pro Chunk-Load/Unload einer ge-malloc't/ge-free't -> zusammen
 * mit den anderen Per-Chunk-Allokationen zerfranst dieser Churn den newlib-Heap
 * (der auf der Wii erst MEM1, dann MEM2 belegt und Freigaben NICHT an die Arena
 * zurueckgibt -> MEM2 sinkt monoton). Der Pool alloziert Slots EINMAL lazy und
 * gibt sie nie frei, sondern ueber eine Free-List wieder aus -> nach dem
 * Working-Set-Peak null Churn, null Fragmentierung fuer diese Puffer.
 * Slots sind alle gleich gross -> ueber Zeiger-Free-List, kein Slot-Index noetig. */
#define CLIENT_CHUNK_BLOCK_BYTES (CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE * 5 / 2)

#ifndef CLIENT_CHUNK_POOL_MAX
#define CLIENT_CHUNK_POOL_MAX 1024 /* > realistischer Client-Chunk-Peak (~760) */
#endif

static uint8_t* g_cc_slot[CLIENT_CHUNK_POOL_MAX]; /* alle je allozierten Slots */
static int g_cc_count = 0;                        /* Anzahl allozierter Slots  */
static int g_cc_cap = CLIENT_CHUNK_POOL_MAX;      /* sinkt bei malloc-Fehler   */
static uint8_t* g_cc_free[CLIENT_CHUNK_POOL_MAX]; /* wiederverwendbare Slots   */
static int g_cc_free_n = 0;

int client_chunk_pool_slots(void) { return g_cc_count; }

static uint8_t* cc_pool_take(void) {
	if(g_cc_free_n > 0)
		return g_cc_free[--g_cc_free_n];
	if(g_cc_count < g_cc_cap) {
		uint8_t* p = malloc(CLIENT_CHUNK_BLOCK_BYTES);
		if(p) {
			g_cc_slot[g_cc_count++] = p;
			return p;
		}
		g_cc_cap = g_cc_count; /* Heap erschoepft -> nicht weiter wachsen */
	}
	return NULL; /* Pool voll/erschoepft -> Aufrufer faellt auf malloc zurueck */
}

static void cc_pool_return(uint8_t* p) {
	if(g_cc_free_n < CLIENT_CHUNK_POOL_MAX)
		g_cc_free[g_cc_free_n++] = p;
}

/* ---- Shared all-air buffer --------------------------------------------------
 * Above the terrain most chunks hold nothing but air with full sky light (2-3
 * of the 8 chunks of a column). They all point to this one read-only buffer
 * instead of their own 10 KB, and need no mesh. Writes go through
 * chunk_make_writable(). Main thread only, like all chunk writes. */
static uint8_t* chunk_air_template(void) {
	static uint8_t* air = NULL;
	if(!air) {
		air = malloc(CLIENT_CHUNK_BLOCK_BYTES);
		if(!air)
			return NULL;
		/* per pair of blocks: type, type, light, light, metadata */
		for(size_t k = 0; k < CLIENT_CHUNK_BLOCK_BYTES; k += 5) {
			air[k + 0] = BLOCK_AIR;
			air[k + 1] = BLOCK_AIR;
			air[k + 2] = 0x0F; /* torch 0, sky 15 */
			air[k + 3] = 0x0F;
			air[k + 4] = 0;
		}
	}
	return air;
}

static void chunk_release_blocks(struct chunk* c) {
	if(c->blocks_shared)
		return;
	if(c->blocks_pooled)
		cc_pool_return(c->blocks);
	else
		free(c->blocks);
}

static void chunk_make_writable(struct chunk* c) {
	if(!c->blocks_shared)
		return;

	uint8_t* own = cc_pool_take();
	bool pooled = own != NULL;
	if(!own)
		own = malloc(CLIENT_CHUNK_BLOCK_BYTES);
	assert(own);

	memcpy(own, c->blocks, CLIENT_CHUNK_BLOCK_BYTES);
	c->blocks = own;
	c->blocks_pooled = pooled;
	c->blocks_shared = false;
}

static void chunk_clear_mesh(struct chunk* c) {
	for(int k = 0; k < 13; k++) {
		if(c->has_displist[k])
			displaylist_destroy(c->mesh + k);
		c->has_displist[k] = false;
	}
	for(int k = 0; k < 6; k++)
		c->reachable[k] = 0x3F; /* air: see-through from every side */
}

bool chunk_share_air(struct chunk* c) {
	assert(c);
	uint8_t* air = chunk_air_template();
	if(!air)
		return false;

	chunk_release_blocks(c);
	c->blocks = air;
	c->blocks_pooled = false;
	c->blocks_shared = true;
	c->has_spawner = false;
	c->has_enchanting_table = false;
	chunk_clear_mesh(c);
	return true;
}

#define CHUNK_INDEX(x, y, z) ((x) + ((z) + (y) * CHUNK_SIZE) * CHUNK_SIZE)
#define CHUNK_LIGHT_INDEX(x, y, z)                                             \
	((x) + ((z) + (y) * (CHUNK_SIZE + 2)) * (CHUNK_SIZE + 2))

void chunk_init(struct chunk* c, struct world* world, w_coord_t x, w_coord_t y,
				w_coord_t z) {
	assert(c && world);

	memset(c->mesh, 0, sizeof(c->mesh));

	c->blocks_shared = false;
	c->ds_in_budget = true;
	c->blocks = cc_pool_take();
	if(c->blocks) {
		c->blocks_pooled = true;
	} else {
		/* Pool erschoepft -> Einzel-malloc als Fallback (wird direkt ge-free't). */
		c->blocks = malloc(CLIENT_CHUNK_BLOCK_BYTES);
		c->blocks_pooled = false;
	}
	assert(c->blocks);

	memset(c->blocks, BLOCK_AIR, CLIENT_CHUNK_BLOCK_BYTES);

	c->x = x;
	c->y = y;
	c->z = z;

	for(int k = 0; k < 13; k++)
		c->has_displist[k] = false;
	c->rebuild_displist = false;
	c->rebuild_priority = false;
	c->rebuild_displist_deferred = false;
	c->has_spawner = false;
	c->has_enchanting_table = false;
	c->world = world;
	c->reference_count = 0;
	c->gpu_adopt_stamp = 0;
	/* Until the mesher has computed the real face connectivity, treat the
	 * chunk as see-through from every side. It used to be left unset
	 * (usually 0 = opaque): every chunk still waiting for the mesher hid
	 * everything behind it from the visibility search, depending on the
	 * viewing direction. */
	for(int k = 0; k < 6; k++)
		c->reachable[k] = 0x3F;
	c->tmp_data.visit_stamp = 0;
	c->tmp_data.from = SIDE_MAX;
	c->tmp_data.used_exit_sides = 0;
	c->tmp_data.steps = 0;

	ilist_chunks_init_field(c);
	ilist_chunks2_init_field(c);

	chunk_live_count++;
}

static void chunk_destroy(struct chunk* c) {
	assert(c);

	chunk_release_blocks(c);

	for(int k = 0; k < 13; k++) {
		if(c->has_displist[k])
			displaylist_destroy(c->mesh + k);
	}

	free(c);

	chunk_live_count--;
}

void chunk_ref(struct chunk* c) {
	assert(c);
	c->reference_count++;
}

void chunk_unref(struct chunk* c) {
	assert(c);
	c->reference_count--;

	if(!c->reference_count)
		chunk_destroy(c);
}

struct block_data chunk_get_block(struct chunk* c, c_coord_t x, c_coord_t y,
								  c_coord_t z) {
	assert(c && x < CHUNK_SIZE && y < CHUNK_SIZE && z < CHUNK_SIZE);

	size_t idx = CHUNK_INDEX(x, y, z) / 2 * 5;
	size_t off = CHUNK_INDEX(x, y, z) % 2;

	/* storage layout:
		type 0
		type 1
		light 0
		light 1
		meta 1/0
	*/

	return (struct block_data) {
		.type = c->blocks[idx + off + 0],
		.metadata = (c->blocks[idx + 4] >> (off * 4)) & 0xF,
		.sky_light = c->blocks[idx + off + 2] & 0xF,
		.torch_light = c->blocks[idx + off + 2] >> 4,
	};
}

// for global world lookup
struct block_data chunk_lookup_block(struct chunk* c, w_coord_t x, w_coord_t y,
									 w_coord_t z) {
	assert(c);
	struct chunk* other = c;

	if(x < 0 || y < 0 || z < 0 || x >= CHUNK_SIZE || y >= CHUNK_SIZE
	   || z >= CHUNK_SIZE)
		other = world_find_chunk(c->world, c->x + x, c->y + y, c->z + z);

	return other ?
		chunk_get_block(other, W2C_COORD(x), W2C_COORD(y), W2C_COORD(z)) :
		(struct block_data) {
			.type = (y < WORLD_HEIGHT) ? 1 : 0,
			.metadata = 0,
			.sky_light = (y < WORLD_HEIGHT) ? 0 : 15,
			.torch_light = 0,
		};
}

static void chunk_trigger_neighbour_update(struct chunk* c, c_coord_t x,
										   c_coord_t y, c_coord_t z) {
	// TODO: diagonal chunks, just sharing edge or single point

	bool cond[6] = {
		x == 0, x == CHUNK_SIZE - 1, y == 0, y == CHUNK_SIZE - 1,
		z == 0, z == CHUNK_SIZE - 1,
	};

	int offset[6][3] = {
		{-1, 0, 0},			{CHUNK_SIZE, 0, 0}, {0, -1, 0},
		{0, CHUNK_SIZE, 0}, {0, 0, -1},			{0, 0, CHUNK_SIZE},
	};

	for(int k = 0; k < 6; k++) {
		if(cond[k]) {
			struct chunk* other
				= world_find_chunk(c->world, c->x + offset[k][0],
								   c->y + offset[k][1], c->z + offset[k][2]);
			if(other)
				other->rebuild_displist = true;
		}
	}
}

static void chunk_schedule_deferred_rebuild(struct chunk* c,
											unsigned int delay_ms) {
	if(c->rebuild_displist)
		return;

	ptime_t due = time_add_ms(time_get(), delay_ms);
	if(!c->rebuild_displist_deferred
	   || time_diff_ms(due, c->rebuild_displist_deferred_at) > 0)
		c->rebuild_displist_deferred_at = due;
	c->rebuild_displist_deferred = true;
}

static void chunk_trigger_neighbour_update_deferred(struct chunk* c, c_coord_t x,
													c_coord_t y, c_coord_t z,
													unsigned int delay_ms) {
	bool cond[6] = {x == 0,		   x == CHUNK_SIZE - 1, y == 0,
					y == CHUNK_SIZE - 1, z == 0,			 z == CHUNK_SIZE - 1};
	int offset[6][3] = {
		{-CHUNK_SIZE, 0, 0}, {CHUNK_SIZE, 0, 0}, {0, -CHUNK_SIZE, 0},
		{0, CHUNK_SIZE, 0}, {0, 0, -1},			{0, 0, CHUNK_SIZE},
	};

	for(int k = 0; k < 6; k++) {
		if(cond[k]) {
			struct chunk* other
				= world_find_chunk(c->world, c->x + offset[k][0],
								   c->y + offset[k][1], c->z + offset[k][2]);
			if(other)
				chunk_schedule_deferred_rebuild(other, delay_ms);
		}
	}
}

void chunk_set_light(struct chunk* c, c_coord_t x, c_coord_t y, c_coord_t z,
					 uint8_t light) {
	assert(c && x < CHUNK_SIZE && y < CHUNK_SIZE && z < CHUNK_SIZE);

	size_t idx = CHUNK_INDEX(x, y, z) / 2 * 5;
	size_t off = CHUNK_INDEX(x, y, z) % 2;

	chunk_make_writable(c);
	c->blocks[idx + off + 2] = light;
	c->rebuild_displist = true;

	chunk_trigger_neighbour_update(c, x, y, z);
}

void chunk_set_block(struct chunk* c, c_coord_t x, c_coord_t y, c_coord_t z,
					 struct block_data blk) {
	assert(c && x < CHUNK_SIZE && y < CHUNK_SIZE && z < CHUNK_SIZE);

	chunk_set_block_raw(c, x, y, z, blk);
	c->rebuild_displist = true;

	chunk_trigger_neighbour_update(c, x, y, z);
}

void chunk_set_block_deferred(struct chunk* c, c_coord_t x, c_coord_t y,
							  c_coord_t z, struct block_data blk,
							  unsigned int delay_ms) {
	assert(c && x < CHUNK_SIZE && y < CHUNK_SIZE && z < CHUNK_SIZE);

	chunk_set_block_raw(c, x, y, z, blk);
	chunk_schedule_deferred_rebuild(c, delay_ms);
	chunk_trigger_neighbour_update_deferred(c, x, y, z, delay_ms);
}

void chunk_set_block_raw(struct chunk* c, c_coord_t x, c_coord_t y,
						 c_coord_t z, struct block_data blk) {
	assert(c && x < CHUNK_SIZE && y < CHUNK_SIZE && z < CHUNK_SIZE);

	size_t idx = CHUNK_INDEX(x, y, z) / 2 * 5;
	size_t off = CHUNK_INDEX(x, y, z) % 2;

	chunk_make_writable(c);
	c->blocks[idx + off + 0] = blk.type;
	c->blocks[idx + off + 2] = (blk.torch_light << 4) | blk.sky_light;
	c->blocks[idx + 4] = (c->blocks[idx + 4] & ~(0x0F << (off * 4)))
		| (blk.metadata << (off * 4));
	if(blk.type == BLOCK_SPAWNER)
		c->has_spawner = true;
	if(blk.type == BLOCK_ENCHANTING_TABLE)
		c->has_enchanting_table = true;
}

bool chunk_check_built(struct chunk* c) {
	assert(c);

	if(c->blocks_shared) {
		/* all air: nothing to mesh */
		c->rebuild_displist = false;
		c->rebuild_displist_deferred = false;
		c->rebuild_priority = false;
		return false;
	}

	if(!c->rebuild_displist && c->rebuild_displist_deferred
	   && time_diff_ms(c->rebuild_displist_deferred_at, time_get()) >= 0) {
		c->rebuild_displist = true;
		c->rebuild_displist_deferred = false;
	}

	if(c->rebuild_displist) {
		if(chunk_mesher_send(c)) {
			c->rebuild_displist = false;
			c->rebuild_priority = false;
		} else {
			static unsigned long mesh_queue_failures;
			mesh_queue_failures++;
			if(mesh_queue_failures == 1 || mesh_queue_failures % 100 == 0)
				CHUNK_STREAM_LOG("[CHUNK_MESHER] queue_full failures=%lu chunk=(%d,%d,%d)\n",
					mesh_queue_failures, (int)c->x, (int)c->y, (int)c->z);
		}
		return true;
	}

	return false;
}

void chunk_pre_render(struct chunk* c, mat4 view, bool has_fog) {
	assert(c && view);

	glm_translate_to(view, (vec3) {c->x, c->y, c->z}, c->model_view);
	c->has_fog = has_fog;
}

static void check_matrix_set(struct chunk* c, bool* needs_matrix) {
	assert(c && needs_matrix);

	if(*needs_matrix) {
		gfx_matrix_modelview(c->model_view);
		gfx_fog(c->has_fog);
		gfx_fog_pos(c->x - gstate.camera.x, c->z - gstate.camera.z,
					gstate.config.fog_distance);
		*needs_matrix = false;
	}
}

#ifdef PLATFORM_DS
/* Quad vertices of one pass, only of the sides chunk_render draws from the
 * camera position (summing all six overestimated chunks next to the camera
 * about twice). */
static size_t chunk_ds_pass_vertices(struct chunk* c, bool pass, float x,
									 float y, float z) {
	const int offset = pass ? 6 : 0;
	const bool side_drawn[6] = {
		[SIDE_TOP] = y > c->y,
		[SIDE_BOTTOM] = y < c->y + CHUNK_SIZE,
		[SIDE_LEFT] = x < c->x + CHUNK_SIZE,
		[SIDE_RIGHT] = x > c->x,
		[SIDE_FRONT] = z < c->z + CHUNK_SIZE,
		[SIDE_BACK] = z > c->z,
	};
	size_t vertices = 0;
	for(int k = 0; k < 6; k++) {
		if(side_drawn[k] && c->has_displist[k + offset])
			vertices += displaylist_ds_vertex_count(c->mesh + k + offset);
	}
	if(!pass && c->has_displist[12])
		vertices += displaylist_ds_vertex_count(c->mesh + 12);
	return vertices;
}

/* Translucent vertices (water) of the chunks drawn so far in the opaque
 * pass; their translucent pass comes after all opaque geometry. */
static size_t chunk_ds_water_promised;

void chunk_ds_frame_begin(void) {
	chunk_ds_water_promised = 0;
	gfx_ds_chunks_begin();
}
#endif

void chunk_render(struct chunk* c, bool pass, float x, float y, float z) {
	assert(c);

	bool needs_matrix = true;
	int offset = pass ? 6 : 0;

#ifdef PLATFORM_DS
	/* DS geometry budget (6144 vertices per frame). The opaque pass draws a
	 * chunk only if, besides its own geometry, its water and the water
	 * promised to the chunks before it still fit; the translucent pass then
	 * draws exactly these chunks. Before, the water pass came last and was
	 * dropped behind the full budget: water vanished depending on the view.
	 * A chunk that does not fit is left out on its own, the smaller ones
	 * behind it are still drawn. */
	if(pass) {
		if(!c->ds_in_budget)
			return;
	} else {
		size_t opaque = chunk_ds_pass_vertices(c, false, x, y, z);
		size_t water = chunk_ds_pass_vertices(c, true, x, y, z);
		c->ds_in_budget = opaque + water == 0
			|| gfx_ds_world_fits(opaque + water + chunk_ds_water_promised);
		if(!c->ds_in_budget)
			return;
		chunk_ds_water_promised += water;
	}
#endif

	if(y < c->y + CHUNK_SIZE && c->has_displist[SIDE_BOTTOM + offset]) {
		check_matrix_set(c, &needs_matrix);
		displaylist_render(c->mesh + SIDE_BOTTOM + offset);
	}

	if(y > c->y && c->has_displist[SIDE_TOP + offset]) {
		check_matrix_set(c, &needs_matrix);
		displaylist_render(c->mesh + SIDE_TOP + offset);
	}

	/* Draw the farther horizontal faces first.  This matters for the
	 * thin/double-sided geometry used by redstone and repeaters. */
	const bool camera_left = x < c->x + CHUNK_SIZE / 2.0f;
	const bool camera_front = z < c->z + CHUNK_SIZE / 2.0f;
	const enum side x_first = camera_left ? SIDE_RIGHT : SIDE_LEFT;
	const enum side z_first = camera_front ? SIDE_BACK : SIDE_FRONT;

	if(x_first == SIDE_LEFT) {
		if(x < c->x + CHUNK_SIZE && c->has_displist[SIDE_LEFT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_LEFT + offset);
		}
		if(x > c->x && c->has_displist[SIDE_RIGHT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_RIGHT + offset);
		}
	} else {
		if(x > c->x && c->has_displist[SIDE_RIGHT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_RIGHT + offset);
		}
		if(x < c->x + CHUNK_SIZE && c->has_displist[SIDE_LEFT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_LEFT + offset);
		}
	}

	if(z_first == SIDE_FRONT) {
		if(z < c->z + CHUNK_SIZE && c->has_displist[SIDE_FRONT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_FRONT + offset);
		}
		if(z > c->z && c->has_displist[SIDE_BACK + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_BACK + offset);
		}
	} else {
		if(z > c->z && c->has_displist[SIDE_BACK + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_BACK + offset);
		}
		if(z < c->z + CHUNK_SIZE && c->has_displist[SIDE_FRONT + offset]) {
			check_matrix_set(c, &needs_matrix);
			displaylist_render(c->mesh + SIDE_FRONT + offset);
		}
	}

	#ifdef GFX_DOUBLESIDED
	if(!pass && c->has_displist[12]) {
		check_matrix_set(c, &needs_matrix);
		gfx_blending(MODE_OFF);
		gfx_fog(false);
		gfx_write_buffers(true, true, true);
		gfx_cull_func(MODE_NONE);
		displaylist_render(c->mesh + 12);
		gfx_cull_func(MODE_BACK);
		gfx_write_buffers(true, true, true);
		gfx_fog(c->has_fog);
		gfx_blending(MODE_OFF);
	}
	#endif
}
