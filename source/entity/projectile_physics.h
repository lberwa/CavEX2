/*
	Copyright (c) 2026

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

/* Flight and swept collision of thrown snowballs/eggs and shot arrows
 * (b1.7.3 values, per tick at 20 ticks/s). No world, entity or graphics
 * state: the server, the client and the unit test share it. */

#ifndef PROJECTILE_PHYSICS_H
#define PROJECTILE_PHYSICS_H

#include <stdbool.h>
#include <stddef.h>

#include "../block/aabb.h"
#include "../cglm/cglm.h"

enum projectile_kind {
	PROJECTILE_SNOWBALL,
	PROJECTILE_EGG,
	PROJECTILE_ARROW,
};

/* the thrower cannot be hit during the first ticks (b1.7.3: 5) */
#define PROJECTILE_IGNORE_OWNER_TICKS 5
/* a flying or stuck projectile is removed after 60 s */
#define PROJECTILE_LIFETIME_TICKS 1200

float projectile_speed(enum projectile_kind k);
float projectile_gravity(enum projectile_kind k);
/* edge of the projectile's cube hitbox */
float projectile_size(enum projectile_kind k);

/* velocity after one tick: drag (0.99 in air, 0.8 in water), then gravity */
void projectile_step_velocity(enum projectile_kind k, vec3 vel,
							  bool in_water);

/* solid boxes of the block at (x, y, z) in world coordinates; returns the
 * count (0 = passable). max is the capacity of out. */
typedef size_t (*projectile_block_boxes)(void* ctx, int x, int y, int z,
										 struct AABB* out, size_t max);

/* Sweep a cube of edge `size` centred on `from` to `to`. Returns true and the
 * fraction t in [0, 1] of the first block box touched; a start point already
 * inside a box returns t = 0. hit_block gets that block's coordinates. */
bool projectile_sweep_blocks(vec3 from, vec3 to, float size,
							 projectile_block_boxes boxes, void* ctx, float* t,
							 int hit_block[3]);

/* the same sweep against one box (an entity's hitbox) */
bool projectile_sweep_box(vec3 from, vec3 to, float size,
						  const struct AABB* box, float* t);

#endif
