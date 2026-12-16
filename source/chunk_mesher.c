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

/* #define SIMULATE_OOM 150 */ /* auskommentiert = deaktiviert */

/* ---- CHUNK DEBUG ---- Auf 1 setzen, nur diese Datei neu kompilieren ---- */
#define CHUNK_MESHER_DEBUG 0
/* ----------------------------------------------------------------------- */
#include "platform/big_bss.h"

#if CHUNK_MESHER_DEBUG
#include <stdarg.h>
#include <stdio.h>
#ifdef PLATFORM_WII
#include <gccore.h>
#endif
#include "network/server_comunication.h"
static void _mdbg(const char* fmt, ...) {
	char buf[192];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	debug_send(buf);
}
#define MDBG(...) _mdbg(__VA_ARGS__)
#else
#define MDBG(...) ((void)0)
#endif

#include <assert.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "chunk_mesher.h"
#include "network/server_local.h"
#include "platform/displaylist.h"
#include "platform/thread.h"
#include "stack.h"
#include "world.h"
#include "block/face_occlusion.h"
#include "graphics/render_block.h"
#include "platform/texture.h"

#define BLK_INDEX(x, y, z)                                                     \
	((x) + ((z) + (y) * (CHUNK_SIZE + 2)) * (CHUNK_SIZE + 2))
#define BLK_INDEX2(x, y, z) ((x) + ((z) + (y) * CHUNK_SIZE) * CHUNK_SIZE)
#define BLK_DATA(b, x, y, z) ((b)[BLK_INDEX((x) + 1, (y) + 1, (z) + 1)])

#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

struct chunk_mesher_rpc {
	struct chunk* chunk;
	bool priority; /* a block of the chunk was dug or placed */
	// ingoing
	struct {
		struct block_data* blocks;
		struct block_data bd_buf[(CHUNK_SIZE + 2) * (CHUNK_SIZE + 2) * (CHUNK_SIZE + 2)];
		uint8_t light_data_buf[(CHUNK_SIZE + 2) * (CHUNK_SIZE + 2) * (CHUNK_SIZE + 2) * 3];
		bool visited_buf[CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE];
		uint8_t queue_buf[CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE * 3];
	} request;
	// outgoing
	struct {
		struct displaylist mesh[13];
		bool has_displist[13];
		uint8_t reachable[6];
	} result;
};

static struct chunk_mesher_rpc rpc_msg[CHUNK_MESHER_QLENGTH] BIG_BSS;
static struct thread_channel mesher_requests;
static struct thread_channel mesher_results;
static struct thread_channel mesher_empty_msg;

/* debug counters for the in-game overlay -- tell us where the mesh pipeline
 * stalls: sent (queued to worker), failed (queue/alloc full), received
 * (results applied), built (worker actually finished a mesh). */
volatile unsigned long chunk_mesher_dbg_sent = 0;
volatile unsigned long chunk_mesher_dbg_failed = 0;
volatile unsigned long chunk_mesher_dbg_recv = 0;
volatile unsigned long chunk_mesher_dbg_built = 0;

/* Mesher-Thread-Stats für die Debug-Anzeige (geschrieben vom Mesher-Thread,
 * gelesen vom Main-Thread – volatile reicht für einfache floats/ints). */
volatile float chunk_mesher_stat_ms_per_build = 0.0f;
volatile float chunk_mesher_stat_builds_per_sec = 0.0f;
volatile int   chunk_mesher_stat_queue_depth = 0;

#ifdef PLATFORM_DS
#include <nds.h>
#include "platform/debug_log.h"
/* Mesher profile (DS), ticks summed between two log lines: s copy of the
 * block neighbourhood in chunk_mesher_send (main thread), l vertex light, t
 * whole build, r reachability search; q quads built. Logged every 3 s as
 * average ms per build. Wall time: includes preemption by higher priority
 * threads. */
static volatile u64 mprof_send, mprof_light, mprof_total, mprof_reach;
static volatile unsigned mprof_builds, mprof_sends, mprof_quads;
#define MPROF_START() u64 _mprof_t0 = tickGetCount()
#define MPROF_ADD(acc) ((acc) += tickGetCount() - _mprof_t0)
#else
#define MPROF_START() ((void)0)
#define MPROF_ADD(acc) ((void)0)
#endif

static int chunk_test_side(enum side* on_sides, c_coord_t x, c_coord_t y,
						   c_coord_t z) {
	assert(on_sides);

	int count = 0;

	if(x == 0)
		on_sides[count++] = SIDE_LEFT;

	if(x == CHUNK_SIZE - 1)
		on_sides[count++] = SIDE_RIGHT;

	if(y == 0)
		on_sides[count++] = SIDE_BOTTOM;

	if(y == CHUNK_SIZE - 1)
		on_sides[count++] = SIDE_TOP;

	if(z == 0)
		on_sides[count++] = SIDE_FRONT;

	if(z == CHUNK_SIZE - 1)
		on_sides[count++] = SIDE_BACK;

	return count;
}

static void chunk_test(struct block_data* bd, struct stack* queue,
					   bool* visited, uint8_t* reachable, c_coord_t x,
					   c_coord_t y, c_coord_t z) {
	assert(bd && queue && visited && reachable);

	if(visited[BLK_INDEX2(x, y, z)]
	   || (blocks[BLK_DATA(bd, x, y, z).type]
		   && !blocks[BLK_DATA(bd, x, y, z).type]->can_see_through))
		return;

	stack_clear(queue);
	stack_push(queue, (uint8_t[]) {x, y, z});
	visited[BLK_INDEX2(x, y, z)] = true;

	uint8_t reached_sides = 0;

	while(!stack_empty(queue)) {
		uint8_t block[3];
		stack_pop(queue, block);

		enum side on_sides[3];
		size_t on_sides_len
			= chunk_test_side(on_sides, block[0], block[1], block[2]);
		assert(on_sides_len <= 3);

		for(size_t k = 0; k < on_sides_len; k++)
			reached_sides |= (1 << on_sides[k]);

		for(int s = 0; s < 6; s++) {
			int nx, ny, nz;
			blocks_side_offset(s, &nx, &ny, &nz);
			nx += block[0];
			ny += block[1];
			nz += block[2];

			if(nx >= 0 && ny >= 0 && nz >= 0 && nx < CHUNK_SIZE
			   && ny < CHUNK_SIZE && nz < CHUNK_SIZE
			   && !visited[BLK_INDEX2(nx, ny, nz)]
			   && (!blocks[BLK_DATA(bd, nx, ny, nz).type]
				   || blocks[BLK_DATA(bd, nx, ny, nz).type]->can_see_through)) {
				stack_push(queue, (uint8_t[]) {nx, ny, nz});
				visited[BLK_INDEX2(nx, ny, nz)] = true;
			}
		}
	}

	for(int s = 0; s < 6; s++) {
		if(reached_sides & (1 << s))
			reachable[s] |= reached_sides;
	}
}

static void chunk_test_init(struct block_data* bd, uint8_t* reachable,
							bool* visited, void* queue_buf) {
	assert(bd && reachable && visited && queue_buf);

	memset(reachable, 0, 6 * sizeof(uint8_t));
	memset(visited, false, CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE);

	struct stack queue;
	queue.element_size = 3;
	queue.index = 0;
	queue.length = CHUNK_SIZE * CHUNK_SIZE * CHUNK_SIZE;
	queue.data = queue_buf;

	for(int y = 0; y < CHUNK_SIZE; y++) {
		for(int x = 0; x < CHUNK_SIZE; x++) {
			chunk_test(bd, &queue, visited, reachable, x, y, 0);
			chunk_test(bd, &queue, visited, reachable, x, 0, y);
			chunk_test(bd, &queue, visited, reachable, 0, x, y);
			chunk_test(bd, &queue, visited, reachable, x, y, CHUNK_SIZE - 1);
			chunk_test(bd, &queue, visited, reachable, x, CHUNK_SIZE - 1, y);
			chunk_test(bd, &queue, visited, reachable, CHUNK_SIZE - 1, x, y);
		}
	}

	/* queue.data zeigt auf queue_buf (statisch) — kein free nötig */
}

/* 1 where a block lets light through for the vertex light average: no
 * block, or a see-through one that does not ignore lighting. Filled at the
 * start of every vertex light pass; avoids following blocks[] for each of
 * the ~70000 samples of a chunk. Only the mesher thread uses it. */
static uint8_t chunk_mesher_light_pass[256];

static void chunk_mesher_light_pass_init(void) {
	for(int k = 0; k < 256; k++)
		chunk_mesher_light_pass[k] = !blocks[k]
			|| (blocks[k]->can_see_through && !blocks[k]->ignore_lighting);
}

/* 1 for a plain full cube: opaque, drawn by render_block_full only, and its
 * side mask is full on every side for every metadata value (glass and ice
 * are full only against their own kind, liquids depend on the metadata, a
 * spawner is empty: all excluded). Such a block between six such blocks
 * has no visible face; chunk_mesher_rebuild skips it without building the
 * neighbour infos and the twelve side mask calls. Filled by the mesher
 * thread; a type is probed again when its registry entry changes. */
static uint8_t chunk_mesher_full_cube[256];
static const struct block* chunk_mesher_full_cube_src[256];

static bool chunk_mesher_probe_full_cube(int type) {
	const struct block* b = blocks[type];
	if(!b || b->transparent || b->renderBlock != render_block_full
	   || b->renderBlockAlways || b->renderBlockAlwaysTransparent
	   || b->double_sided || !b->getSideMask)
		return false;

	/* a different full cube as neighbour: catches "full only against my
	 * own kind" */
	struct block_data other
		= {.type = (type == BLOCK_STONE) ? BLOCK_DIRT : BLOCK_STONE};
	struct block_info other_info = {.block = &other};
	for(int meta = 0; meta < 16; meta++) {
		struct block_data self = {.type = (uint8_t)type, .metadata = meta,
								  .sky_light = 15};
		struct block_info self_info = {.block = &self};
		for(int k = 0; k < SIDE_MAX; k++) {
			if(b->getSideMask(&self_info, (enum side)k, &other_info)
			   != face_occlusion_full())
				return false;
		}
	}
	return true;
}

static void chunk_mesher_full_cube_refresh(void) {
	for(int k = 0; k < 256; k++) {
		if(chunk_mesher_full_cube_src[k] != blocks[k]) {
			chunk_mesher_full_cube_src[k] = blocks[k];
			chunk_mesher_full_cube[k] = chunk_mesher_probe_full_cube(k);
		}
	}
}

/* Average light of the (up to) four blocks around a vertex, darkened by the
 * number of blocks that let no light through (ambient occlusion). */
static inline uint8_t chunk_mesher_vertex_avg(struct block_data a,
											  struct block_data b,
											  struct block_data c,
											  struct block_data d) {
	static const int shade_table[5] = {0, 5, 3, 1, 0};
	int sum_sky = 0, sum_torch = 0, count = 0;
#define VL_ADD(q)                                                              \
	if(chunk_mesher_light_pass[(q).type]) {                                    \
		sum_sky += (q).sky_light;                                              \
		sum_torch += (q).torch_light;                                          \
		count++;                                                               \
	}
	VL_ADD(a)
	VL_ADD(b)
	VL_ADD(c)
	VL_ADD(d)
#undef VL_ADD
	sum_torch = count > 0 ? (sum_torch + count - 1) / count : 0;
	sum_sky = count > 0 ? (sum_sky + count - 1) / count : 0;
	sum_torch = MAX(sum_torch - shade_table[count], 0);
	sum_sky = MAX(sum_sky - shade_table[count], 0);
	return (uint8_t)((sum_torch << 4) | sum_sky);
}

static void chunk_mesher_vertex_light(struct block_data* bd,
									  uint8_t* light_data) {
	assert(bd && light_data);

	/* refreshed per chunk (cheap): blocks can be registered at run time */
	chunk_mesher_light_pass_init();

	/* MUSS int sein, nicht c_coord_t (uint32_t): BLK_DATA(bd, x, y-1, z) bei
	 * y=0 wuerde mit uint32_t zu y-1=0xFFFFFFFF und damit zu einem massiven
	 * Out-of-Bounds-Schreibzugriff fuehren -> Crash im Mesher-Thread. */
	for(int y = 0; y < CHUNK_SIZE + 2; y++) {
		for(int z = 0; z < CHUNK_SIZE + 2; z++) {
			for(int x = 0; x < CHUNK_SIZE + 2; x++) {
				uint8_t* out = light_data + BLK_INDEX(x, y, z) * 3;

				if(x != CHUNK_SIZE + 1 && z != CHUNK_SIZE + 1)
					out[0] = chunk_mesher_vertex_avg(
						BLK_DATA(bd, x + 0, y - 1, z + 0),
						BLK_DATA(bd, x - 1, y - 1, z + 0),
						BLK_DATA(bd, x + 0, y - 1, z - 1),
						BLK_DATA(bd, x - 1, y - 1, z - 1));

				if(y != CHUNK_SIZE + 1 && z != CHUNK_SIZE + 1)
					out[1] = chunk_mesher_vertex_avg(
						BLK_DATA(bd, x - 1, y + 0, z + 0),
						BLK_DATA(bd, x - 1, y - 1, z + 0),
						BLK_DATA(bd, x - 1, y + 0, z - 1),
						BLK_DATA(bd, x - 1, y - 1, z - 1));

				if(x != CHUNK_SIZE + 1 && y != CHUNK_SIZE + 1)
					out[2] = chunk_mesher_vertex_avg(
						BLK_DATA(bd, x + 0, y + 0, z - 1),
						BLK_DATA(bd, x - 1, y + 0, z - 1),
						BLK_DATA(bd, x + 0, y - 1, z - 1),
						BLK_DATA(bd, x - 1, y - 1, z - 1));
			}
		}
	}
}

#ifdef PLATFORM_DS
/* Face merging (greedy meshing) for the DS, see chunk_mesher_rebuild. Faces
 * are addressed in their plane: p = the coordinate across the face, u = the
 * direction the inner loops visit first, v = the rows. Top/bottom: p = y,
 * u = x, v = z. Front/back: p = z, u = x, v = y. Left/right: p = x, u = z,
 * v = y. */
/* Face merging on the DS, T-junction free. The DS snaps every vertex to
 * whole pixels: a corner of one quad lying on the edge of a larger quad
 * (T-junction) opens cracks of up to a pixel that the sky shows through.
 * Free greedy rectangles did that all over the place.
 *
 * Each plane of faces is cut into a fixed grid of 4x4 cells. A cell whose
 * 16 faces all look the same becomes one quad; all other faces stay single
 * quads. An edge of a merged cell is kept whole only where nothing else can
 * have a corner on it: the cell on the other side is merged as well (it
 * then shares exactly this edge) and only air lies in front of the faces
 * along it. Otherwise the edge gets a corner at every block, matching the
 * single faces or walls next to it, and the cell is drawn as a fan around
 * its middle. Edges on the chunk border are always split. */
#define CM_CELL 4
#define CM_CELLS (CHUNK_SIZE / CM_CELL)
#define CM_LOOKS 255

struct cm_look {
	uint16_t tex;
	uint8_t luminance, light;
};

/* only the mesher thread meshes; look of each mergeable face, 0: none */
static uint8_t cm_face_look[SIDE_MAX][CHUNK_SIZE][CHUNK_SIZE][CHUNK_SIZE];
static struct cm_look cm_looks[CM_LOOKS + 1];
static int cm_look_count, cm_look_last;
static bool cm_any[SIDE_MAX][CHUNK_SIZE];

/* First of the four vertex light entries of a side (render_block_side_adv). */
static const uint8_t cm_light_index[SIDE_MAX] = {
	[SIDE_BOTTOM] = 0, [SIDE_TOP] = 4,  [SIDE_LEFT] = 8,
	[SIDE_RIGHT] = 12, [SIDE_FRONT] = 16, [SIDE_BACK] = 20,
};

/* chunk position of the face at (p, u, v) of side s */
static void cm_block(enum side s, int p, int u, int v, int* x, int* y,
					 int* z) {
	switch(s) {
		case SIDE_TOP:
		case SIDE_BOTTOM: *x = u; *y = p; *z = v; break;
		case SIDE_FRONT:
		case SIDE_BACK: *x = u; *y = v; *z = p; break;
		default: *x = p; *y = v; *z = u; break;
	}
}

static void cm_single(struct displaylist* d, enum side s, int p, int u, int v,
					  const struct cm_look* look) {
	uint8_t light[24];
	memset(light, look->light, sizeof(light));
	int x, y, z;
	cm_block(s, p, u, v, &x, &y, &z);
	render_block_full_rect(d + s, x, y, z, s, 1, 1, look->tex, look->luminance,
						   light);
}

/* Records one mergeable face; returns the vertices written right away. */
static size_t cm_face(struct displaylist* d, enum side s, int p, int u, int v,
					  uint16_t tex, uint8_t luminance, uint8_t light) {
	struct cm_look look = {.tex = tex, .luminance = luminance, .light = light};
	int id = 0;
	if(cm_look_last && cm_looks[cm_look_last].tex == tex
	   && cm_looks[cm_look_last].luminance == luminance
	   && cm_looks[cm_look_last].light == light) {
		id = cm_look_last;
	} else {
		for(int k = 1; k <= cm_look_count; k++) {
			if(cm_looks[k].tex == tex && cm_looks[k].luminance == luminance
			   && cm_looks[k].light == light) {
				id = k;
				break;
			}
		}
		if(!id) {
			if(cm_look_count >= CM_LOOKS) {
				cm_single(d, s, p, u, v, &look);
				return 4;
			}
			id = ++cm_look_count;
			cm_looks[id] = look;
		}
		cm_look_last = id;
	}
	cm_face_look[s][p][v][u] = (uint8_t)id;
	cm_any[s][p] = true;
	return 0;
}

static void cm_reset(void) {
	memset(cm_face_look, 0, sizeof(cm_face_look));
	memset(cm_any, 0, sizeof(cm_any));
	cm_look_count = 0;
	cm_look_last = 0;
}

/* look of a cell if all its faces share it, else 0 */
static int cm_cell_look(enum side s, int p, int cu, int cv) {
	int id = cm_face_look[s][p][cv * CM_CELL][cu * CM_CELL];
	if(!id)
		return 0;
	for(int v = 0; v < CM_CELL; v++) {
		for(int u = 0; u < CM_CELL; u++) {
			if(cm_face_look[s][p][cv * CM_CELL + v][cu * CM_CELL + u] != id)
				return 0;
		}
	}
	return id;
}

static bool cm_air_in_front(struct block_data* bd, enum side s, int p, int u,
							int v) {
	int x, y, z, ox, oy, oz;
	cm_block(s, p, u, v, &x, &y, &z);
	blocks_side_offset(s, &ox, &oy, &oz);
	return !blocks[BLK_DATA(bd, x + ox, y + oy, z + oz).type];
}

/* Whether edge e (0: u-, 1: u+, 2: v-, 3: v+) of a merged cell can stay
 * whole; symmetric, the merged cell behind it decides the same. */
static bool cm_edge_whole(struct block_data* bd, enum side s, int p,
						  const uint8_t cells[CM_CELLS][CM_CELLS], int cu,
						  int cv, int e) {
	static const int du[4] = {-1, 1, 0, 0}, dv[4] = {0, 0, -1, 1};
	int nu = cu + du[e], nv = cv + dv[e];
	if(nu < 0 || nu >= CM_CELLS || nv < 0 || nv >= CM_CELLS || !cells[nv][nu])
		return false;
	for(int k = 0; k < CM_CELL; k++) {
		int u, v; /* our face along the edge */
		switch(e) {
			case 0: u = cu * CM_CELL; v = cv * CM_CELL + k; break;
			case 1: u = cu * CM_CELL + CM_CELL - 1; v = cv * CM_CELL + k; break;
			case 2: u = cu * CM_CELL + k; v = cv * CM_CELL; break;
			default: u = cu * CM_CELL + k; v = cv * CM_CELL + CM_CELL - 1; break;
		}
		if(!cm_air_in_front(bd, s, p, u, v)
		   || !cm_air_in_front(bd, s, p, u + du[e], v + dv[e]))
			return false;
	}
	return true;
}

/* Emits a merged cell; returns the vertices written. */
static size_t cm_cell(struct displaylist* d, enum side s, int p, int cu,
					  int cv, const bool whole[4], const struct cm_look* look) {
	/* corners counterclockwise in (u, v), 1/16 blocks */
	int16_t ring[4 * CM_CELL][2];
	int n = 0;
	const int16_t u0 = cu * CM_CELL * 16, v0 = cv * CM_CELL * 16;
	const int16_t len = CM_CELL * 16;
	/* along v- (u rising), u+ (v rising), v+ (u falling), u- (v falling) */
	static const int order[4] = {2, 1, 3, 0};
	for(int side_k = 0; side_k < 4; side_k++) {
		int e = order[side_k];
		int steps = whole[e] ? 1 : CM_CELL;
		for(int k = 0; k < steps; k++) {
			int16_t a = (int16_t)(k * len / steps);
			int16_t* q = ring[n++];
			switch(e) {
				case 2: q[0] = u0 + a; q[1] = v0; break;
				case 1: q[0] = u0 + len; q[1] = v0 + a; break;
				case 3: q[0] = u0 + len - a; q[1] = v0 + len; break;
				default: q[0] = u0; q[1] = v0 + len - a; break;
			}
		}
	}

	if(n == 4) {
		render_block_full_poly(d + s, s, p, (const int16_t(*)[2])ring,
							   look->tex, look->luminance, look->light);
		return 4;
	}

	/* fan of quads around the middle, each taking two boundary steps */
	size_t vertices = 0;
	for(int k = 0; k < n; k += 2) {
		int16_t quad[4][2] = {
			{u0 + len / 2, v0 + len / 2},
			{ring[k][0], ring[k][1]},
			{ring[(k + 1) % n][0], ring[(k + 1) % n][1]},
			{ring[(k + 2) % n][0], ring[(k + 2) % n][1]},
		};
		if(k + 1 == n) { /* odd count: a triangle, last corner repeated */
			quad[2][0] = quad[3][0] = ring[0][0];
			quad[2][1] = quad[3][1] = ring[0][1];
		}
		render_block_full_poly(d + s, s, p, (const int16_t(*)[2])quad,
							   look->tex, look->luminance, look->light);
		vertices += 4;
	}
	return vertices;
}

/* Emits all recorded faces; adds the vertices per side. */
static void cm_finish(struct displaylist* d, struct block_data* bd,
					  size_t* vertices) {
	for(int s = 0; s < SIDE_MAX; s++) {
		for(int p = 0; p < CHUNK_SIZE; p++) {
			if(!cm_any[s][p])
				continue;
			uint8_t cells[CM_CELLS][CM_CELLS];
			for(int cv = 0; cv < CM_CELLS; cv++)
				for(int cu = 0; cu < CM_CELLS; cu++)
					cells[cv][cu] = (uint8_t)cm_cell_look(s, p, cu, cv);

			for(int cv = 0; cv < CM_CELLS; cv++) {
				for(int cu = 0; cu < CM_CELLS; cu++) {
					if(cells[cv][cu]) {
						bool whole[4];
						for(int e = 0; e < 4; e++)
							whole[e] = cm_edge_whole(bd, s, p, cells, cu, cv, e);
						vertices[s] += cm_cell(d, s, p, cu, cv, whole,
											   cm_looks + cells[cv][cu]);
						continue;
					}
					for(int v = cv * CM_CELL; v < (cv + 1) * CM_CELL; v++) {
						for(int u = cu * CM_CELL; u < (cu + 1) * CM_CELL; u++) {
							int id = cm_face_look[s][p][v][u];
							if(id) {
								cm_single(d, s, p, u, v, cm_looks + id);
								vertices[s] += 4;
							}
						}
					}
				}
			}
		}
	}
}
#endif

static void chunk_mesher_rebuild(struct block_data* bd, w_coord_t cx,
								 w_coord_t cy, w_coord_t cz,
								 struct displaylist* d, bool count_only,
								 size_t* vertices, uint8_t* light_data_buf) {
	assert(bd && d && vertices);

	uint8_t* light_data = NULL;
	bool light_data_initialized = false;
	(void)light_data_buf;

	for(int k = 0; k < 13; k++)
		vertices[k] = 0;

	chunk_mesher_full_cube_refresh();
	const uint8_t* full = chunk_mesher_full_cube;

#ifdef PLATFORM_DS
	/* Face merging: equal visible faces of full cubes become one quad per
	 * rectangle (see cm_face). Needs the repeating block tiles of the DS,
	 * with the atlas a larger quad would run into the neighbour textures.
	 * Only faces with the same light at all four corners merge, the vertex
	 * light would otherwise be interpolated over the whole rectangle. */
#ifdef CAVEX_DS_NO_MERGE
	const bool merge = false;
#else
	const bool merge = !count_only && tex_ds_tiles_ready();
#endif
	if(merge)
		cm_reset();
#endif

	for(c_coord_t y = 0; y < CHUNK_SIZE; y++) {
		for(c_coord_t z = 0; z < CHUNK_SIZE; z++) {
			for(c_coord_t x = 0; x < CHUNK_SIZE; x++) {
				struct block_data local = BLK_DATA(bd, x, y, z);

				/* Full cube enclosed by full cubes: every face is hidden and
				 * nothing else is drawn for it (the slow path below would
				 * find exactly that). Most blocks below the surface. */
				if(full[local.type]) {
					int ix = (int)x, iy = (int)y, iz = (int)z;
					if(full[BLK_DATA(bd, ix - 1, iy, iz).type]
					   && full[BLK_DATA(bd, ix + 1, iy, iz).type]
					   && full[BLK_DATA(bd, ix, iy - 1, iz).type]
					   && full[BLK_DATA(bd, ix, iy + 1, iz).type]
					   && full[BLK_DATA(bd, ix, iy, iz - 1).type]
					   && full[BLK_DATA(bd, ix, iy, iz + 1).type])
						continue;
				}

					if(blocks[local.type]) {
						struct block_data neighbours[6];
						struct block_data neighbours_ext[26];
						struct block_info neighbours_info[6];

						for(int k = 0; k < SIDE_MAX; k++) {
							enum side s = (enum side)k;

						int ox, oy, oz;
						blocks_side_offset(s, &ox, &oy, &oz);

						neighbours[k] = BLK_DATA(bd, x + ox, y + oy, z + oz);

							neighbours_info[k] = (struct block_info) {
								.block = neighbours + k,
								.neighbours = NULL,
								.neighbours_ext = NULL,
								.x = cx + x + ox,
								.y = cy + y + oy,
								.z = cz + z + oz,
							};
						}

						bool want_ext = (local.type == BLOCK_REDSTONE_WIRE);
						if (want_ext) {
							int ei = 0;
							for (int dz = -1; dz <= 1; ++dz) {
								for (int dy = -1; dy <= 1; ++dy) {
									for (int dx = -1; dx <= 1; ++dx) {
										if (dx == 0 && dy == 0 && dz == 0) continue;
										neighbours_ext[ei++] = BLK_DATA(bd, x + dx, y + dy, z + dz);
									}
								}
							}
						}

						struct block_info local_info = (struct block_info) {
							.block = &local,
							.neighbours = neighbours,
							.neighbours_ext = want_ext ? neighbours_ext : NULL,
							.x = cx + x,
							.y = cy + y,
							.z = cz + z,
						};

					uint8_t vertex_light[24];
					bool light_loaded = count_only;

					for(int k = 0; k < SIDE_MAX; k++) {
						enum side s = (enum side)k;

						bool face_visible = true;

						if(blocks[neighbours[k].type]
						   && ((!blocks[local.type]->transparent
								&& !blocks[neighbours[k].type]->transparent)
							   || blocks[local.type]->transparent)) {
							struct face_occlusion* a
								= blocks[local.type]->getSideMask(
									&local_info, s, neighbours_info + k);
							struct face_occlusion* b
								= blocks[neighbours[k].type]->getSideMask(
									neighbours_info + k,
									blocks_side_opposite(s), &local_info);

							face_visible = face_occlusion_test(a, b);
						}

						int dp_index = k;

						if(blocks[local.type]->transparent)
							dp_index += 6;

						if(blocks[local.type]->double_sided)
							dp_index = 12;

						if(face_visible
						   || blocks[local.type]->renderBlockAlways) {
							if(!light_data) {
								light_data = light_data_buf;
								if(!light_data_initialized) {
									MPROF_START();
									chunk_mesher_vertex_light(bd, light_data);
									MPROF_ADD(mprof_light);
									light_data_initialized = true;
								}
							}

							if(!light_loaded) {
								light_loaded = true;
								vertex_light[0]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 0)
													 * 3
												 + 0];
								vertex_light[1]
									= light_data[BLK_INDEX(x + 1, y + 0, z + 0)
													 * 3
												 + 0];
								vertex_light[2]
									= light_data[BLK_INDEX(x + 1, y + 0, z + 1)
													 * 3
												 + 0];
								vertex_light[3]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 1)
													 * 3
												 + 0];
								vertex_light[4]
									= light_data[BLK_INDEX(x + 0, y + 2, z + 0)
													 * 3
												 + 0];
								vertex_light[5]
									= light_data[BLK_INDEX(x + 1, y + 2, z + 0)
													 * 3
												 + 0];
								vertex_light[6]
									= light_data[BLK_INDEX(x + 1, y + 2, z + 1)
													 * 3
												 + 0];
								vertex_light[7]
									= light_data[BLK_INDEX(x + 0, y + 2, z + 1)
													 * 3
												 + 0];

								vertex_light[8]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 0)
													 * 3
												 + 1];
								vertex_light[9]
									= light_data[BLK_INDEX(x + 0, y + 1, z + 0)
													 * 3
												 + 1];
								vertex_light[10]
									= light_data[BLK_INDEX(x + 0, y + 1, z + 1)
													 * 3
												 + 1];
								vertex_light[11]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 1)
													 * 3
												 + 1];
								vertex_light[12]
									= light_data[BLK_INDEX(x + 2, y + 0, z + 0)
													 * 3
												 + 1];
								vertex_light[13]
									= light_data[BLK_INDEX(x + 2, y + 1, z + 0)
													 * 3
												 + 1];
								vertex_light[14]
									= light_data[BLK_INDEX(x + 2, y + 1, z + 1)
													 * 3
												 + 1];
								vertex_light[15]
									= light_data[BLK_INDEX(x + 2, y + 0, z + 1)
													 * 3
												 + 1];

								vertex_light[16]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 0)
													 * 3
												 + 2];
								vertex_light[17]
									= light_data[BLK_INDEX(x + 1, y + 0, z + 0)
													 * 3
												 + 2];
								vertex_light[18]
									= light_data[BLK_INDEX(x + 1, y + 1, z + 0)
													 * 3
												 + 2];
								vertex_light[19]
									= light_data[BLK_INDEX(x + 0, y + 1, z + 0)
													 * 3
												 + 2];
								vertex_light[20]
									= light_data[BLK_INDEX(x + 0, y + 0, z + 2)
													 * 3
												 + 2];
								vertex_light[21]
									= light_data[BLK_INDEX(x + 1, y + 0, z + 2)
													 * 3
												 + 2];
								vertex_light[22]
									= light_data[BLK_INDEX(x + 1, y + 1, z + 2)
													 * 3
												 + 2];
								vertex_light[23]
									= light_data[BLK_INDEX(x + 0, y + 1, z + 2)
													 * 3
												 + 2];
							}
						}

#ifdef PLATFORM_DS
						int light_at = cm_light_index[k];
						if(merge && face_visible && full[local.type]
						   && vertex_light[light_at] == vertex_light[light_at + 1]
						   && vertex_light[light_at] == vertex_light[light_at + 2]
						   && vertex_light[light_at] == vertex_light[light_at + 3]) {
							int p, u, v;
							switch(s) {
								case SIDE_TOP:
								case SIDE_BOTTOM: p = y; u = x; v = z; break;
								case SIDE_FRONT:
								case SIDE_BACK: p = z; u = x; v = y; break;
								default: p = x; u = z; v = y; break;
							}
							vertices[k] += cm_face(
								d, s, p, u, v,
								blocks[local.type]->getTextureIndex(&local_info,
																	s),
								blocks[local.type]->luminance,
								vertex_light[light_at]);
						} else
#endif
						if(face_visible)
							vertices[dp_index]
								+= blocks[local.type]->renderBlock(
									   d + dp_index, &local_info, s,
									   neighbours_info + k, vertex_light,
									   count_only)
								* 4;

						if(blocks[local.type]->renderBlockAlways) {
							int always_dp_index = dp_index;
							if(blocks[local.type]->double_sided
							   || local.type == BLOCK_REPEATER_OFF
							   || local.type == BLOCK_REPEATER_ON)
								always_dp_index = 12;

							vertices[always_dp_index]
								+= blocks[local.type]->renderBlockAlways(
									   d + always_dp_index, &local_info, s,
									   neighbours_info + k, vertex_light,
									   count_only)
								* 4;
						}

							if(blocks[local.type]->renderBlockAlwaysTransparent) {
								const int dp_trans = k + 6;
								vertices[dp_trans]
									+= blocks[local.type]->renderBlockAlwaysTransparent(
										   d + dp_trans, &local_info, s,
										   neighbours_info + k, vertex_light,
										   count_only)
									* 4;
							}

						}
					}
				}
			}
		}

#ifdef PLATFORM_DS
	if(merge)
		cm_finish(d, bd, vertices);
#endif

	/* light_data zeigt auf light_data_buf (statisch) — kein free nötig. */
}

static void chunk_mesher_build(struct chunk_mesher_rpc* req) {
	MPROF_START();
	for(int k = 0; k < 13; k++) {
		req->result.has_displist[k] = false;
#ifdef PLATFORM_WII
		/* Wii: pos(3x int16) + texcoord(2x uint16) + color(1x uint8) = 11 bytes. */
		displaylist_init(req->result.mesh + k, 64, 3 * 2 + 2 * 2 + 1);
#else
		displaylist_init(req->result.mesh + k, 64, 3 * 2 + 2 * 2 + 1);
#endif
#ifdef PLATFORM_DS
		/* opaque sides: block atlas only, drawn with the repeating tiles */
		req->result.mesh[k].ds_tiled = k < 6;
#endif
	}

	size_t vertices[13];
	chunk_mesher_rebuild(req->request.blocks, req->chunk->x, req->chunk->y,
						 req->chunk->z, req->result.mesh, false, vertices,
						 req->request.light_data_buf);

	for(int k = 0; k < 13; k++) {
		if(!req->result.mesh[k].failed && vertices[k] > 0
		   && vertices[k] <= 0xFFFF * 4) {
			displaylist_finalize(req->result.mesh + k, vertices[k]);
			req->result.has_displist[k] = true;
		} else {
			displaylist_destroy(req->result.mesh + k);
		}
	}

#ifdef PLATFORM_DS
	u64 reach_t0 = tickGetCount();
#endif
	chunk_test_init(req->request.blocks, req->result.reachable,
					req->request.visited_buf, req->request.queue_buf);
	chunk_mesher_dbg_built++;
#ifdef PLATFORM_DS
	mprof_reach += tickGetCount() - reach_t0;
	for(int k = 0; k < 13; k++)
		mprof_quads += vertices[k];
	MPROF_ADD(mprof_total);
	mprof_builds++;
	static ptime_t last;
	if(time_diff_ms(last, time_get()) >= 3000 && mprof_builds > 0) {
		last = time_get();
#define MPROF_MS(t, n) ((unsigned)((t) * 1000 / TICK_FREQ / ((n) ? (n) : 1)))
		DLOG("msh n%u s%u l%u t%u r%u q%u", mprof_builds,
			 MPROF_MS(mprof_send, mprof_sends), MPROF_MS(mprof_light, mprof_builds),
			 MPROF_MS(mprof_total, mprof_builds), MPROF_MS(mprof_reach, mprof_builds),
			 mprof_quads / 4 / mprof_builds); /* 4 vertices per quad */
#undef MPROF_MS
		mprof_send = mprof_light = mprof_total = mprof_reach = 0;
		mprof_builds = mprof_sends = mprof_quads = 0;
	}
#endif
}

#ifdef PLATFORM_DS
static u8 mesher_thread_prio;
#endif

static void* chunk_mesher_local_thread(void* user) {
	ptime_t last_build_time = time_get();
#ifdef PLATFORM_DS
	mesher_thread_prio = threadGetSelf()->baseprio;
#endif

	while(1) {
		struct chunk_mesher_rpc* request;
		tchannel_receive(&mesher_requests, (void**)&request, true);

		/* Queue-Tiefe = belegte Slots = Kapazität minus freie Empty-Slots.
		 * Nur auf PC verfügbar (pthreads-Channel hat .count); auf Wii bleibt
		 * der Wert auf 0. */
#ifdef PLATFORM_PC
		chunk_mesher_stat_queue_depth
			= (int)CHUNK_MESHER_QLENGTH - (int)mesher_empty_msg.count;
#endif

		ptime_t t0 = time_get();
#ifdef PLATFORM_DS
		/* The mesher runs below the server thread (see thread.c). A chunk
		 * with a dug or placed block is built above it, so the change shows
		 * after one build instead of waiting for the server's spare time. */
		if(request->priority)
			threadSetPrio(threadGetSelf(), MAIN_THREAD_PRIO + 1);
#endif
		chunk_mesher_build(request);
#ifdef PLATFORM_DS
		if(request->priority)
			threadSetPrio(threadGetSelf(), mesher_thread_prio);
#endif
		ptime_t t1 = time_get();

		float ms = (float)time_diff_ms(t0, t1);
		/* Vergangene Zeit seit letztem Build für builds/s */
		float period_ms = (float)time_diff_ms(last_build_time, t1);
		last_build_time = t1;

		chunk_mesher_stat_ms_per_build
			= chunk_mesher_stat_ms_per_build * 0.9f + ms * 0.1f;
		float inst_bps = (period_ms > 0.0f) ? (1000.0f / period_ms) : 0.0f;
		chunk_mesher_stat_builds_per_sec
			= chunk_mesher_stat_builds_per_sec * 0.9f + inst_bps * 0.1f;

		tchannel_send(&mesher_results, request, true);
	}

	return NULL;
}

void chunk_mesher_init() {
	tchannel_init(&mesher_requests, CHUNK_MESHER_QLENGTH);
	tchannel_init(&mesher_results, CHUNK_MESHER_QLENGTH);
	tchannel_init(&mesher_empty_msg, CHUNK_MESHER_QLENGTH);

	for(int k = 0; k < CHUNK_MESHER_QLENGTH; k++)
		tchannel_send(&mesher_empty_msg, rpc_msg + k, true);

	/* static: auf dem DS liegt der calico-Scheduler-Zustand in struct thread,
	 * der darf nach Rueckkehr dieser Funktion nicht vom Stack verschwinden. */
	static struct thread t;
	/* Priority 64: well ABOVE the local server thread (priority 8). On the single-core
	 * Wii the server (chunk generation) used to preempt the mesher (was priority
	 * 4), so the mesher starved and a backlog of dirty chunks never got rebuilt --
	 * block break/place and freshly generated chunks stayed unrendered. Giving the
	 * mesher the higher priority makes meshing win over generation: the worker
	 * only blocks waiting for requests, so when there is meshing to do it preempts
	 * generation, and generation transparently uses the leftover time. */
#ifdef PLATFORM_DS
	iprintf(" mesher: thread_create\n");
#endif
	thread_create(&t, chunk_mesher_local_thread, NULL, 64);
#ifdef PLATFORM_DS
	iprintf(" mesher: thread %s\n", t.stack ? "ok" : "NO MEM");
#endif
}

void chunk_mesher_receive() {
	struct chunk_mesher_rpc* result;

	while(tchannel_receive(&mesher_results, (void**)&result, false)) {
		if(result->chunk->blocks_shared) {
			/* became an all-air chunk while it was meshed: keep it empty */
			for(int k = 0; k < 13; k++)
				if(result->result.has_displist[k])
					displaylist_destroy(result->result.mesh + k);
			chunk_unref(result->chunk);
			tchannel_send(&mesher_empty_msg, result, true);
			chunk_mesher_dbg_recv++;
			continue;
		}

		for(int k = 0; k < 13; k++) {
			if(result->chunk->has_displist[k])
				displaylist_destroy(result->chunk->mesh + k);

			result->chunk->mesh[k] = result->result.mesh[k];
			result->chunk->has_displist[k] = result->result.has_displist[k];
		}

		for(int k = 0; k < 6; k++)
			result->chunk->reachable[k] = result->result.reachable[k];

		chunk_unref(result->chunk);

		tchannel_send(&mesher_empty_msg, result, true);
		chunk_mesher_dbg_recv++;
	}
}

bool chunk_mesher_send(struct chunk* c) {
	assert(c);

	struct chunk_mesher_rpc* request;
	if(!tchannel_receive(&mesher_empty_msg, (void**)&request, false)) {
		chunk_mesher_dbg_failed++;
		static int queue_full_log = 0;
		if(++queue_full_log % 200 == 1)
			MDBG("[MESHER] queue full fail=%lu sent=%lu built=%lu recv=%lu\n",
				 chunk_mesher_dbg_failed, chunk_mesher_dbg_sent,
				 chunk_mesher_dbg_built, chunk_mesher_dbg_recv);
		return false;
	}

	/* bd_buf liegt direkt im statischen RPC-Slot (BSS) — kein Heap-malloc,
	 * kein OOM-Risiko durch Fragmentierung. */
	struct block_data* bd = request->request.bd_buf;

#ifdef SIMULATE_OOM
	{
		struct mallinfo _mi = mallinfo();
		if((size_t)_mi.uordblks > (size_t)(SIMULATE_OOM) * 1024 * 1024) {
			chunk_mesher_dbg_failed++;
			tchannel_send(&mesher_empty_msg, request, true);
			static int vd_decrement_cooldown = 0;
			if(vd_decrement_cooldown <= 0) {
				if(g_effective_view_distance > 1)
					g_effective_view_distance--;
				vd_decrement_cooldown = 40;
			} else {
				vd_decrement_cooldown--;
			}
			return false;
		}
	}
#endif

	chunk_ref(c);

	/* Ref alle Nachbar-Chunks (3x3x3 minus Mitte) bevor wir bd befuellen.
	 * chunk_lookup_block greift auf Nachbarn zu (Offset -1..+CHUNK_SIZE).
	 * Ohne Ref koennte ein Nachbar zwischen zwei Schleifeniterationen
	 * freigegeben werden -> use-after-free in chunk_get_block. */
	struct chunk* neighbours[27];
	int nb_count = 0;
	for(int dy = -1; dy <= 1; dy++) {
		for(int dz = -1; dz <= 1; dz++) {
			for(int dx = -1; dx <= 1; dx++) {
				if(dx == 0 && dy == 0 && dz == 0)
					continue; /* c selbst ist bereits geref-t */
				struct chunk* nb = world_find_chunk(
					c->world,
					c->x + dx * CHUNK_SIZE,
					c->y + dy * CHUNK_SIZE,
					c->z + dz * CHUNK_SIZE);
				if(nb) {
					chunk_ref(nb);
					neighbours[nb_count++] = nb;
				}
			}
		}
	}

	request->chunk = c;
	request->priority = c->rebuild_priority;
	request->request.blocks = bd;
	MPROF_START();

	for(w_coord_t y = -1; y < CHUNK_SIZE + 1; y++) {
		for(w_coord_t z = -1; z < CHUNK_SIZE + 1; z++) {
			for(w_coord_t x = -1; x < CHUNK_SIZE + 1; x++) {
				BLK_DATA(bd, x, y, z) = chunk_lookup_block(c, x, y, z);
			}
		}
	}

	for(int i = 0; i < nb_count; i++)
		chunk_unref(neighbours[i]);
	MPROF_ADD(mprof_send);
#ifdef PLATFORM_DS
	mprof_sends++;
#endif

	tchannel_send(&mesher_requests, request, true);
	chunk_mesher_dbg_sent++;
	return true;
}
