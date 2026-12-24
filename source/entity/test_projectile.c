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

/* Unit tests for the projectile flight and swept collision
 * (projectile_physics.c). Only built by the test_projectile target, which
 * defines PROJECTILE_TESTING; the Wii/DS Makefiles compile every .c file of
 * this directory. */

#ifdef PROJECTILE_TESTING

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "projectile_physics.h"

static int failures = 0, checks = 0;
#define CHECK(cond, ...)                                                       \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
			printf(__VA_ARGS__);                                               \
			printf("\n");                                                      \
		}                                                                      \
	} while(0)

static bool near(float a, float b) {
	return fabsf(a - b) < 1e-4F;
}

/* mock world: a few blocks, each either a full cube or a fence post */
enum mock_kind { MOCK_CUBE, MOCK_FENCE };
struct mock_block {
	int x, y, z;
	enum mock_kind kind;
};
struct mock_world {
	struct mock_block blocks[8];
	int count;
};

static size_t mock_boxes(void* ctx, int x, int y, int z, struct AABB* out,
						 size_t max) {
	struct mock_world* w = ctx;
	if(max < 1)
		return 0;
	for(int i = 0; i < w->count; i++) {
		struct mock_block* b = w->blocks + i;
		if(b->x != x || b->y != y || b->z != z)
			continue;
		if(b->kind == MOCK_CUBE)
			*out = (struct AABB) {x, y, z, x + 1, y + 1, z + 1};
		else
			*out = (struct AABB) {x + 0.375F, y, z + 0.375F, x + 0.625F,
								  y + 1.5F, z + 0.625F};
		return 1;
	}
	return 0;
}

static void test_projectile_values(void) {
	CHECK(near(projectile_speed(PROJECTILE_SNOWBALL), 1.5F), "snowball speed");
	CHECK(near(projectile_speed(PROJECTILE_EGG), 1.5F), "egg speed");
	CHECK(near(projectile_speed(PROJECTILE_ARROW), 3.0F), "arrow speed");
	CHECK(near(projectile_gravity(PROJECTILE_SNOWBALL), 0.03F),
		  "snowball gravity");
	CHECK(near(projectile_gravity(PROJECTILE_EGG), 0.03F), "egg gravity");
	CHECK(near(projectile_gravity(PROJECTILE_ARROW), 0.05F), "arrow gravity");
	CHECK(near(projectile_size(PROJECTILE_SNOWBALL), 0.25F), "snowball size");
	CHECK(near(projectile_size(PROJECTILE_EGG), 0.25F), "egg size");
	CHECK(near(projectile_size(PROJECTILE_ARROW), 0.5F), "arrow size");
	CHECK(PROJECTILE_IGNORE_OWNER_TICKS == 5, "owner ignore ticks");
	CHECK(PROJECTILE_LIFETIME_TICKS == 1200, "lifetime");
}

static void test_projectile_step_velocity(void) {
	vec3 v = {3.0F, 0.0F, 0.0F};
	projectile_step_velocity(PROJECTILE_ARROW, v, false);
	CHECK(near(v[0], 2.97F) && near(v[1], -0.05F) && near(v[2], 0.0F),
		  "arrow in air: %f %f %f", v[0], v[1], v[2]);

	vec3 w = {1.0F, 0.0F, 0.0F};
	projectile_step_velocity(PROJECTILE_SNOWBALL, w, true);
	CHECK(near(w[0], 0.8F) && near(w[1], -0.03F) && near(w[2], 0.0F),
		  "snowball in water: %f %f %f", w[0], w[1], w[2]);
}

static void test_projectile_no_tunnel_wall(void) {
	struct mock_world mw = {.blocks = {{2, 10, 0, MOCK_CUBE}}, .count = 1};
	float t = -1.0F;
	int hb[3] = {0, 0, 0};
	bool hit = projectile_sweep_blocks((vec3) {0.5F, 10.5F, 0.5F},
									   (vec3) {3.5F, 10.5F, 0.5F}, 0.5F,
									   mock_boxes, &mw, &t, hb);
	CHECK(hit, "wall: hit");
	CHECK(hb[0] == 2 && hb[1] == 10 && hb[2] == 0, "wall: block %d %d %d",
		  hb[0], hb[1], hb[2]);
	CHECK(near(t, (2.0F - 0.25F - 0.5F) / 3.0F), "wall: t = %f", t);
}

static void test_projectile_no_tunnel_fence(void) {
	struct mock_world mw = {.blocks = {{2, 10, 0, MOCK_FENCE}}, .count = 1};
	float t = -1.0F;
	int hb[3];
	bool hit = projectile_sweep_blocks((vec3) {0.5F, 10.5F, 0.5F},
									   (vec3) {3.5F, 10.5F, 0.5F}, 0.5F,
									   mock_boxes, &mw, &t, hb);
	CHECK(hit, "fence: hit");
	CHECK(near(t, (2.375F - 0.25F - 0.5F) / 3.0F), "fence: t = %f", t);
}

static void test_projectile_no_tunnel_entity(void) {
	struct AABB mob = {1.7F, 9.0F, 0.2F, 2.3F, 10.8F, 0.8F};
	float t = -1.0F;
	bool hit = projectile_sweep_box((vec3) {0.5F, 10.5F, 0.5F},
									(vec3) {3.5F, 10.5F, 0.5F}, 0.5F, &mob,
									&t);
	CHECK(hit, "entity: hit");
	CHECK(t >= 0.0F && 0.5F + 3.0F * t < 2.0F, "entity: t = %f", t);
}

static void test_projectile_miss(void) {
	struct mock_world mw = {.blocks = {{2, 10, 0, MOCK_CUBE}}, .count = 1};
	float t;
	int hb[3];
	CHECK(!projectile_sweep_blocks((vec3) {0.5F, 11.5F, 0.5F},
								   (vec3) {3.5F, 11.5F, 0.5F}, 0.5F,
								   mock_boxes, &mw, &t, hb),
		  "miss above the wall");

	struct AABB mob = {1.7F, 9.0F, 0.2F, 2.3F, 10.8F, 0.8F};
	CHECK(!projectile_sweep_box((vec3) {0.5F, 12.5F, 0.5F},
								(vec3) {3.5F, 12.5F, 0.5F}, 0.5F, &mob, &t),
		  "miss above the mob");
}

static void test_projectile_spawn_inside_block(void) {
	struct mock_world mw = {.blocks = {{0, 10, 0, MOCK_CUBE}}, .count = 1};
	float t = -1.0F;
	int hb[3];
	bool hit = projectile_sweep_blocks((vec3) {0.5F, 10.5F, 0.5F},
									   (vec3) {3.5F, 10.5F, 0.5F}, 0.25F,
									   mock_boxes, &mw, &t, hb);
	CHECK(hit && t == 0.0F, "inside: hit at t = 0 (hit %d, t = %f)", hit, t);
}

int main(void) {
	test_projectile_values();
	test_projectile_step_velocity();
	test_projectile_no_tunnel_wall();
	test_projectile_no_tunnel_fence();
	test_projectile_no_tunnel_entity();
	test_projectile_miss();
	test_projectile_spawn_inside_block();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#endif
