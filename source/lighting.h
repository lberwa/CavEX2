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

#ifndef LIGHTING_H
#define LIGHTING_H

#include "stack.h"
#include "world.h"

/* Range of one light update around the changed block (cube half size). */
#define LIGHTING_UPDATE_RADIUS 18
#define LIGHTING_UPDATE_SIDE (LIGHTING_UPDATE_RADIUS * 2 + 1)

/* Working memory of lighting_update_at_block(), kept by a caller that updates
 * light often (one per thread) so that no update has to allocate and clear
 * it. Zero-initialise; the queued bitset is all zero again after every
 * update, the queue keeps its capacity. */
struct lighting_scratch {
	uint8_t queued[(LIGHTING_UPDATE_SIDE * LIGHTING_UPDATE_SIDE
					* LIGHTING_UPDATE_SIDE + 7) / 8];
	struct stack queue;
	bool queue_ready;
	bool busy; /* another thread got here first: it uses a temporary one */
};

struct world_modification_entry {
	w_coord_t x, y, z;
	struct block_data blk;
	/* the block was already set when queued, only the light is pending */
	bool applied;
};

/* Removes the queued light updates inside section (cx, cz) (chunk coordinates),
 * keeping the order of the others; returns how many were removed. Called when the
 * section unloads: a queued update would otherwise reach a missing chunk. */
size_t lighting_updates_drop_section(struct stack* updates, w_coord_t cx,
									 w_coord_t cz);

void lighting_heightmap_update(uint8_t* heightmap, c_coord_t x, w_coord_t y,
							   c_coord_t z, uint8_t type,
							   bool (*get_block)(void* user, c_coord_t x,
												 w_coord_t y, c_coord_t z,
												 struct block_data* blk),
							   void* user);

void lighting_update_at_block(
	struct world_modification_entry source, bool ignore_sky_light,
	bool (*get_block)(void* user, w_coord_t x, w_coord_t y, w_coord_t z,
					  struct block_data* blk, uint8_t* height),
	void (*set_light)(void* user, w_coord_t x, w_coord_t y, w_coord_t z,
					  uint8_t light),
	void* user, struct lighting_scratch* scratch);

#endif
