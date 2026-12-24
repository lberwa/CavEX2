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

#include <math.h>

#include "projectile_physics.h"

#define PROJECTILE_DRAG_AIR 0.99F
#define PROJECTILE_DRAG_WATER 0.8F
/* boxes per block the sweep asks for (fences, stairs: a few) */
#define PROJECTILE_MAX_BOXES 8

float projectile_speed(enum projectile_kind k) {
	return k == PROJECTILE_ARROW ? 3.0F : 1.5F;
}

float projectile_gravity(enum projectile_kind k) {
	return k == PROJECTILE_ARROW ? 0.05F : 0.03F;
}

float projectile_size(enum projectile_kind k) {
	return k == PROJECTILE_ARROW ? 0.5F : 0.25F;
}

void projectile_step_velocity(enum projectile_kind k, vec3 vel,
							  bool in_water) {
	float drag = in_water ? PROJECTILE_DRAG_WATER : PROJECTILE_DRAG_AIR;
	glm_vec3_scale(vel, drag, vel);
	vel[1] -= projectile_gravity(k);
}

/* Segment from + t * (to - from), t in [0, 1], against the box grown by
 * `half` on every side (the moving cube shrunk to a point). A start inside
 * gives t = 0; only touching a face from outside is no hit. */
static bool sweep_point_box(const vec3 from, const vec3 to, float half,
							const struct AABB* box, float* t) {
	float lo[3] = {box->x1 - half, box->y1 - half, box->z1 - half};
	float hi[3] = {box->x2 + half, box->y2 + half, box->z2 + half};
	float tmin = 0.0F, tmax = 1.0F;

	for(int k = 0; k < 3; k++) {
		float d = to[k] - from[k];
		if(fabsf(d) < 1e-9F) {
			if(from[k] <= lo[k] || from[k] >= hi[k])
				return false;
			continue;
		}
		float t1 = (lo[k] - from[k]) / d;
		float t2 = (hi[k] - from[k]) / d;
		if(t1 > t2) {
			float tmp = t1;
			t1 = t2;
			t2 = tmp;
		}
		if(t1 > tmin)
			tmin = t1;
		if(t2 < tmax)
			tmax = t2;
		if(tmin >= tmax)
			return false;
	}

	*t = tmin;
	return true;
}

bool projectile_sweep_box(vec3 from, vec3 to, float size,
						  const struct AABB* box, float* t) {
	return sweep_point_box(from, to, size * 0.5F, box, t);
}

bool projectile_sweep_blocks(vec3 from, vec3 to, float size,
							 projectile_block_boxes boxes, void* ctx, float* t,
							 int hit_block[3]) {
	float half = size * 0.5F;
	int lo[3], hi[3];
	for(int k = 0; k < 3; k++) {
		lo[k] = (int)floorf(fminf(from[k], to[k]) - half);
		hi[k] = (int)floorf(fmaxf(from[k], to[k]) + half);
	}
	/* fences and walls reach 1.5 blocks up from the block below */
	lo[1]--;

	bool found = false;
	float best = 2.0F;
	for(int x = lo[0]; x <= hi[0]; x++) {
		for(int y = lo[1]; y <= hi[1]; y++) {
			for(int z = lo[2]; z <= hi[2]; z++) {
				struct AABB b[PROJECTILE_MAX_BOXES];
				size_t n = boxes(ctx, x, y, z, b, PROJECTILE_MAX_BOXES);
				for(size_t i = 0; i < n; i++) {
					float bt;
					if(sweep_point_box(from, to, half, b + i, &bt)
					   && bt < best) {
						best = bt;
						found = true;
						hit_block[0] = x;
						hit_block[1] = y;
						hit_block[2] = z;
					}
				}
			}
		}
	}

	if(found)
		*t = best;
	return found;
}
