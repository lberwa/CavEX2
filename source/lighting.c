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

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "lighting.h"
#ifdef PLATFORM_DS
#include <nds.h>
#endif

void lighting_heightmap_update(uint8_t* heightmap, c_coord_t x, w_coord_t y,
							   c_coord_t z, uint8_t type,
							   bool (*get_block)(void* user, c_coord_t x,
												 w_coord_t y, c_coord_t z,
												 struct block_data* blk),
							   void* user) {
	assert(heightmap && get_block);

	uint8_t* height = heightmap + x + z * CHUNK_SIZE;

	if(blocks[type]
	   && (!blocks[type]->can_see_through || blocks[type]->opacity > 0)) {
		if(y >= *height)
			*height = y + 1;
	} else if(y < *height) {
		while(*height > 0) {
			struct block_data blk;

			if(get_block(user, x, *height - 1, z, &blk) && blocks[blk.type]
			   && (!blocks[blk.type]->can_see_through
				   || blocks[blk.type]->opacity > 0))
				break;

			(*height)--;
		}
	}
}

struct lighting_update_entry {
	w_coord_t x, y, z;
};

static inline int8_t MAX_I8(int8_t a, int8_t b) {
	return a > b ? a : b;
}

static bool lighting_queue_push_once(struct stack* queue, uint8_t* queued,
									 int radius, struct lighting_update_entry origin,
									 struct lighting_update_entry entry) {
	int dx = entry.x - origin.x;
	int dy = entry.y - origin.y;
	int dz = entry.z - origin.z;
	if(dx < -radius || dx > radius || dy < -radius || dy > radius
	   || dz < -radius || dz > radius)
		return false;

	int side = radius * 2 + 1;
	size_t idx = (size_t)(dx + radius)
		+ (size_t)(dy + radius) * (size_t)side
		+ (size_t)(dz + radius) * (size_t)side * (size_t)side;
	if(queued[idx >> 3] & (1u << (idx & 7)))
		return false;

	queued[idx >> 3] |= (uint8_t)(1u << (idx & 7));
	stack_push(queue, &entry);
	return true;
}

/* Takes the scratch unless another thread is using it. The ARMv5 of the DS
 * has no atomic exchange, a short interrupt lock does the same there (one
 * core, threads only switch from interrupts or blocking calls). */
static bool lighting_scratch_claim(struct lighting_scratch* scratch) {
#ifdef PLATFORM_DS
	ArmIrqState st = armIrqLockByPsr();
	bool was_busy = scratch->busy;
	scratch->busy = true;
	armIrqUnlockByPsr(st);
	return !was_busy;
#else
	return !__atomic_exchange_n(&scratch->busy, true, __ATOMIC_ACQUIRE);
#endif
}

static void lighting_scratch_release(struct lighting_scratch* scratch) {
#ifdef PLATFORM_DS
	scratch->busy = false;
#else
	__atomic_store_n(&scratch->busy, false, __ATOMIC_RELEASE);
#endif
}

void lighting_update_at_block(
	struct world_modification_entry source, bool ignore_sky_light,
	bool (*get_block)(void* user, w_coord_t x, w_coord_t y, w_coord_t z,
					  struct block_data* blk, uint8_t* height),
	void (*set_light)(void* user, w_coord_t x, w_coord_t y, w_coord_t z,
					  uint8_t light),
	void* user, struct lighting_scratch* scratch) {
	assert(get_block && set_light);

	const int radius = LIGHTING_UPDATE_RADIUS;
	int side = LIGHTING_UPDATE_SIDE;

	/* Without a caller provided scratch, use a temporary one: the queued
	 * bitset takes one bit per cell, 6.3 KiB instead of 50 KiB. */
	struct lighting_scratch* tmp = NULL;
	struct lighting_scratch* claimed = NULL;
	if(scratch) {
		if(lighting_scratch_claim(scratch))
			claimed = scratch;
		else
			scratch = NULL;
	}
	if(!scratch) {
		tmp = calloc(1, sizeof(*tmp));
		if(!tmp)
			return;
		scratch = tmp;
	}
	if(!scratch->queue_ready) {
		stack_create(&scratch->queue, 128,
					 sizeof(struct lighting_update_entry));
		scratch->queue_ready = true;
	}
	uint8_t* queued = scratch->queued;
	struct stack* queue = &scratch->queue;
	struct lighting_update_entry origin = {
		.x = source.x,
		.y = source.y,
		.z = source.z,
	};
	lighting_queue_push_once(queue, queued, radius, origin, origin);

	while(!stack_empty(queue)) {
		struct lighting_update_entry current;
		stack_pop(queue, &current);

		/* Allow this block to be queued again: a neighbour processed later may
		 * still change its light. Only duplicates *while queued* are avoided. */
		{
			int dx = current.x - origin.x + radius;
			int dy = current.y - origin.y + radius;
			int dz = current.z - origin.z + radius;
			size_t idx = (size_t)dx + (size_t)dy * (size_t)side
				+ (size_t)dz * (size_t)side * (size_t)side;
			queued[idx >> 3] &= (uint8_t)~(1u << (idx & 7));
		}

		uint8_t column_height;
		struct block_data old;
		bool old_exists = get_block(user, current.x, current.y, current.z, &old,
									&column_height);
		assert(old_exists);

		uint8_t old_light = (old.torch_light << 4) | old.sky_light;
		uint8_t new_light_sky = 0, new_light_torch = 0;

		if(!ignore_sky_light && current.y >= column_height)
			new_light_sky = 0xF;

		if(blocks[old.type])
			new_light_torch = blocks[old.type]->luminance;

		if(!blocks[old.type] || blocks[old.type]->can_see_through) {
			for(enum side s = 0; s < SIDE_MAX; s++) {
				int x, y, z;
				blocks_side_offset(s, &x, &y, &z);

				struct block_data other;
				bool other_exists
					= get_block(user, current.x + x, current.y + y,
								current.z + z, &other, NULL);

				if(other_exists) {
					int8_t opacity = blocks[old.type] ?
						MAX_I8(blocks[old.type]->opacity, 1) :
						1;

					new_light_sky
						= MAX_I8(MAX_I8((int8_t)other.sky_light - opacity, 0),
								 new_light_sky);
					new_light_torch
						= MAX_I8(MAX_I8((int8_t)other.torch_light - opacity, 0),
								 new_light_torch);
				}
			}
		}

		uint8_t new_light = (new_light_torch << 4) | new_light_sky;

		if(old_light != new_light
		   || (source.x == current.x && source.y == current.y
			   && source.z == current.z)) {
			set_light(user, current.x, current.y, current.z, new_light);

			for(enum side s = 0; s < SIDE_MAX; s++) {
				int x, y, z;
				blocks_side_offset(s, &x, &y, &z);

				if(get_block(user, current.x + x, current.y + y, current.z + z,
							 NULL, NULL)) {
					lighting_queue_push_once(queue, queued, radius, origin,
											  (struct lighting_update_entry) {
												  .x = current.x + x,
												  .y = current.y + y,
												  .z = current.z + z,
											  });
				}
			}
		}
	}

	if(tmp) {
		stack_destroy(&tmp->queue);
		free(tmp);
	}
	if(claimed)
		lighting_scratch_release(claimed);
}
