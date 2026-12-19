/*
	Copyright (c) 2026 lberwa

	This file is part of CavEX.

	CavEX is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <math.h>
#include <string.h>

#include "server_guard.h"

/* actions per second and burst, per enum guard_action. The client waits
 * 250 ms between digs, so 6/s leaves room for jitter. */
static const struct {
	float per_second;
	float burst;
} guard_rates[GUARD_ACTION_COUNT] = {
	[GUARD_DIG] = {6.0F, 8.0F},
	[GUARD_PLACE] = {6.0F, 8.0F},
	[GUARD_ATTACK] = {15.0F, 20.0F}, /* fast clicking, no client cooldown */
	[GUARD_IGNITE] = {2.0F, 3.0F},
	[GUARD_ITEM_USE] = {5.0F, 8.0F},
};

void guard_reset(struct guard_player* g, const float eye[3], int dim,
				 uint32_t now_ms) {
	g->eye[0] = eye[0];
	g->eye[1] = eye[1];
	g->eye[2] = eye[2];
	g->dim = dim;
	g->eye_ms = now_ms;
	g->dig_active = false;
	g->budget_h = GUARD_MOVE_SLACK;
	g->budget_v = GUARD_MOVE_SLACK;
	g->base_feet = eye[1] - GUARD_EYE_HEIGHT;
	g->hover_feet = g->base_feet;
	g->hover_ms = now_ms;
	g->knock_bonus = 0.0F;
	/* old packets are still on their way: wait for the client to arrive */
	g->correcting = true;
	g->correction_counts = false;
	g->correction_ms = now_ms;
	g->correction_start_ms = now_ms;

	/* on the first reset the buckets start full; later resets (server
	 * teleports) keep buckets and violations, a teleport wipes no record */
	if(!g->started) {
		g->started = true;
		for(int i = 0; i < GUARD_ACTION_COUNT; i++) {
			g->buckets[i].tokens = guard_rates[i].burst;
			g->buckets[i].last_ms = now_ms;
		}
	}
}

bool guard_in_reach(const struct guard_player* g, const float target[3],
					float tolerance) {
	float dx = target[0] - g->eye[0];
	float dy = target[1] - g->eye[1];
	float dz = target[2] - g->eye[2];
	float r = GUARD_REACH + tolerance;
	return dx * dx + dy * dy + dz * dz <= r * r;
}

bool guard_rate(struct guard_player* g, enum guard_action a, uint32_t now_ms) {
	struct guard_bucket* b = g->buckets + a;
	uint32_t dt = now_ms - b->last_ms;
	b->last_ms = now_ms;
	b->tokens += guard_rates[a].per_second * (float)dt / 1000.0F;
	if(b->tokens > guard_rates[a].burst)
		b->tokens = guard_rates[a].burst;
	if(b->tokens < 1.0F)
		return false;
	b->tokens -= 1.0F;
	return true;
}

void guard_dig_start(struct guard_player* g, int x, int y, int z,
					 uint32_t now_ms) {
	g->dig_active = true;
	g->dig_x = x;
	g->dig_y = y;
	g->dig_z = z;
	g->dig_start_ms = now_ms;
}

enum guard_result guard_dig_finish(struct guard_player* g, int x, int y, int z,
								   int expected_delay_ms, uint32_t now_ms) {
	bool started = g->dig_active && g->dig_x == x && g->dig_y == y
		&& g->dig_z == z;
	g->dig_active = false;
	if(!started || expected_delay_ms < 0)
		return GUARD_REJECT;

	float needed = (float)expected_delay_ms * GUARD_DIG_TIME_FACTOR
		- (float)GUARD_DIG_TIME_SLACK_MS;
	return (float)(now_ms - g->dig_start_ms) >= needed ? GUARD_OK :
														 GUARD_REJECT;
}

bool guard_violation(struct guard_player* g, uint32_t now_ms) {
	const int size = GUARD_KICK_VIOLATIONS + 1;
	g->violations[g->violation_next] = now_ms;
	g->violation_next = (g->violation_next + 1) % size;
	if(g->violation_count < size)
		g->violation_count++;

	int recent = 0;
	for(int i = 0; i < g->violation_count; i++)
		if(now_ms - g->violations[i] < GUARD_KICK_WINDOW_MS)
			recent++;
	return recent > GUARD_KICK_VIOLATIONS;
}

/* ------------------------------------------------------------- movement */

static void player_box(const float eye[3], float shrink, struct AABB* box) {
	float feet = eye[1] - GUARD_EYE_HEIGHT;
	float half = GUARD_PLAYER_WIDTH / 2.0F - shrink;
	*box = (struct AABB) {
		eye[0] - half, feet + shrink, eye[2] - half,
		eye[0] + half, feet + GUARD_PLAYER_HEIGHT - shrink, eye[2] + half,
	};
}

/* does `box` overlap a collision box of a loaded block? */
static bool box_collides(const struct guard_world* w, struct AABB* box) {
	int x1 = (int)floorf(box->x1), x2 = (int)floorf(box->x2);
	int y1 = (int)floorf(box->y1), y2 = (int)floorf(box->y2);
	int z1 = (int)floorf(box->z1), z2 = (int)floorf(box->z2);
	for(int x = x1; x <= x2; x++) {
		for(int y = y1; y <= y2; y++) {
			for(int z = z1; z <= z2; z++) {
				if(w->cell(w->ctx, x, y, z) & GUARD_CELL_UNLOADED)
					continue;
				struct AABB b[8];
				int n = w->boxes(w->ctx, x, y, z, b, 8);
				for(int k = 0; k < n; k++) {
					aabb_translate(b + k, (float)x, (float)y, (float)z);
					if(aabb_intersection(box, b + k))
						return true;
				}
			}
		}
	}
	return false;
}

/* union of the cell flags of all blocks `box` touches */
static unsigned box_cells(const struct guard_world* w, struct AABB* box) {
	unsigned flags = 0;
	for(int x = (int)floorf(box->x1); x <= (int)floorf(box->x2); x++)
		for(int y = (int)floorf(box->y1); y <= (int)floorf(box->y2); y++)
			for(int z = (int)floorf(box->z1); z <= (int)floorf(box->z2); z++)
				flags |= w->cell(w->ctx, x, y, z);
	return flags;
}

/* is there a block top just below the feet? The footprint is the full
 * hitbox plus a margin: a player may stand with a sliver over an edge. */
static bool on_ground(const struct guard_world* w, const float eye[3]) {
	struct AABB feet;
	player_box(eye, -GUARD_COLLISION_EPS, &feet);
	float y = eye[1] - GUARD_EYE_HEIGHT;
	feet.y1 = y - 2.0F * GUARD_COLLISION_EPS;
	feet.y2 = y - 0.001F;
	/* the host does not know what is below: assume ground */
	return box_collides(w, &feet)
		|| (box_cells(w, &feet) & GUARD_CELL_UNLOADED);
}

/* is the straight way from `from` to `to` free of solid blocks? */
static bool line_free(const struct guard_world* w, const float from[3],
					  const float to[3]) {
	float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
	float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	int steps = (int)ceilf(len / GUARD_SWEEP_STEP);
	if(steps < 1)
		steps = 1;
	for(int i = 1; i <= steps; i++) {
		float t = (float)i / (float)steps;
		float p[3] = {from[0] + d[0] * t, from[1] + d[1] * t,
					  from[2] + d[2] * t};
		struct AABB box;
		player_box(p, GUARD_COLLISION_EPS, &box);
		if(box_collides(w, &box))
			return false;
	}
	return true;
}

/* Is there a way from `from` to `to`: the straight line, or vertical then
 * horizontal (stepping up), or horizontal then vertical (stepping down)?
 * The client moves the axes one after the other; between two samples the
 * straight line cut the corner of a bed, slab or stair the player had
 * jumped onto, an honest player walking on a bed got kicked. A wall stays
 * a wall: it blocks all three ways. */
static bool path_free(const struct guard_world* w, const float from[3],
					  const float to[3]) {
	if(line_free(w, from, to))
		return true;
	float up_first[3] = {from[0], to[1], from[2]};
	if(line_free(w, from, up_first) && line_free(w, up_first, to))
		return true;
	float across_first[3] = {to[0], from[1], to[2]};
	return line_free(w, from, across_first) && line_free(w, across_first, to);
}

static float dist3(const float a[3], const float b[3]) {
	float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
	return sqrtf(dx * dx + dy * dy + dz * dz);
}

/* a rejected move: the client gets `eye` back and must arrive there - unless
 * it rides: it sits on its vehicle and can never arrive, so a rider's
 * refused move is only counted */
static enum guard_result move_reject(struct guard_player* g, uint32_t now_ms) {
	if(g->riding)
		return GUARD_REJECT;
	g->correcting = true;
	g->correction_counts = true;
	g->correction_ms = now_ms;
	g->correction_start_ms = now_ms;
	return GUARD_REJECT;
}

enum guard_result guard_check_move(struct guard_player* g,
								   const struct guard_world* w,
								   const struct guard_move* m,
								   uint32_t now_ms) {
	if(g->correcting) {
		if(dist3(m->eye, g->eye) > GUARD_CORRECTION_RADIUS) {
			/* in flight, or a client that ignores a correction. A server
			 * teleport never counts: delivery can take long (portal
			 * chunks, relay), and ignoring it gains the client nothing */
			return g->correction_counts
					&& now_ms - g->correction_start_ms
						> GUARD_CORRECTION_GRACE_MS ?
				GUARD_REJECT :
				GUARD_DROP;
		}
		g->correcting = false;
	}

	g->riding = m->riding;

	/* refill the budgets for the time since the last update */
	uint32_t dt = now_ms - g->eye_ms;
	if(dt > GUARD_ELAPSED_CAP_MS)
		dt = GUARD_ELAPSED_CAP_MS;
	float secs = (float)dt / 1000.0F;
	bool flight = m->creative && m->flying;
	float v_h = m->riding ? GUARD_VEHICLE_SPEED_MAX :
		flight            ? GUARD_FLY_SPEED_MAX :
							GUARD_WALK_SPEED_MAX;
	float cap_h = v_h * GUARD_ELAPSED_CAP_MS / 1000.0F + GUARD_MOVE_SLACK;
	float cap_v
		= GUARD_FLY_VSPEED_MAX * GUARD_ELAPSED_CAP_MS / 1000.0F
		+ GUARD_MOVE_SLACK;
	float budget_h = fminf(g->budget_h + v_h * secs, cap_h);
	float budget_v = fminf(g->budget_v + GUARD_FLY_VSPEED_MAX * secs, cap_v);
	bool knocked = (int32_t)(g->knock_until_ms - now_ms) > 0;
	float bonus = knocked ? g->knock_bonus : 0.0F;

	if(m->flying && !m->creative)
		return move_reject(g, now_ms);

	float dx = m->eye[0] - g->eye[0], dz = m->eye[2] - g->eye[2];
	float dist_h = sqrtf(dx * dx + dz * dz);
	if(dist_h > budget_h + bonus)
		return move_reject(g, now_ms);

	struct AABB box;
	player_box(m->eye, -GUARD_COLLISION_EPS, &box);
	unsigned cells = box_cells(w, &box);
	bool supported = m->riding || flight
		|| (cells & (GUARD_CELL_LIQUID | GUARD_CELL_CLIMBABLE));
	bool grounded = on_ground(w, m->eye);
	float feet = m->eye[1] - GUARD_EYE_HEIGHT;
	float rise = m->eye[1] - g->eye[1];

	if(rise > 0.0F) {
		if(supported) {
			if(rise > budget_v + bonus)
				return move_reject(g, now_ms);
		} else if(!knocked && feet - g->base_feet > GUARD_JUMP_RISE_MAX) {
			return move_reject(g, now_ms);
		}
	}

	/* survival: staying up in the air without falling */
	bool falling = feet < g->hover_feet - 0.05F;
	if(supported || grounded || knocked || falling) {
		g->hover_ms = now_ms;
		g->hover_feet = feet;
	} else {
		if(feet > g->hover_feet)
			g->hover_feet = feet;
		if(now_ms - g->hover_ms > GUARD_AIRBORNE_MAX_MS)
			return move_reject(g, now_ms);
	}

	/* no way into or through solid blocks; a player already stuck in a
	 * block (placed there) may move out. A rider's hitbox reaches into the
	 * block under its vehicle: no wall check while riding. */
	struct AABB here;
	player_box(g->eye, GUARD_COLLISION_EPS, &here);
	if(!m->riding && !box_collides(w, &here) && !path_free(w, g->eye, m->eye))
		return move_reject(g, now_ms);

	/* accepted: use up the budgets */
	float use_h = dist_h;
	if(knocked) {
		float from_bonus = fminf(use_h, g->knock_bonus);
		g->knock_bonus -= from_bonus;
		use_h -= from_bonus;
	}
	g->budget_h = budget_h - use_h;
	g->budget_v = budget_v - (rise > 0.0F && supported ? rise : 0.0F);
	if(g->budget_v < 0.0F)
		g->budget_v = 0.0F;
	if(grounded || supported)
		g->base_feet = feet;
	g->eye[0] = m->eye[0];
	g->eye[1] = m->eye[1];
	g->eye[2] = m->eye[2];
	g->eye_ms = now_ms;
	return GUARD_OK;
}

void guard_accepted_eye(const struct guard_player* g, float out[3]) {
	out[0] = g->eye[0];
	out[1] = g->eye[1];
	out[2] = g->eye[2];
}

enum guard_result guard_correction_due(struct guard_player* g,
									   uint32_t now_ms) {
	if(!g->correcting || now_ms - g->correction_ms < GUARD_CORRECTION_TIMEOUT_MS)
		return GUARD_OK;
	g->correction_ms = now_ms;
	/* counts only after the grace: before, the client may still be on its
	 * way; a server teleport never counts */
	return g->correction_counts
			&& now_ms - g->correction_start_ms > GUARD_CORRECTION_GRACE_MS ?
		GUARD_REJECT :
		GUARD_DROP;
}

void guard_knockback(struct guard_player* g, const float vel[3],
					 uint32_t now_ms) {
	float speed = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
	g->knock_bonus += GUARD_KNOCKBACK_FACTOR * speed;
	g->knock_until_ms = now_ms + GUARD_KNOCKBACK_MS;
}
