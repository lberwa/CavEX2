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

#ifndef SERVER_GUARD_H
#define SERVER_GUARD_H

/* Plausibility checks the server runs on everything a remote client sends:
 * a client may only do what an honest player could have done. Pure logic:
 * the time comes in as a parameter (monotonic milliseconds), the world is
 * read through callbacks, so the checks are testable on their own. */

#include <stdbool.h>
#include <stdint.h>

#include "../block/aabb.h"

/* reach of a player (blocks, from the eye) and the tolerance on top for
 * movement during the action and latency */
#define GUARD_REACH 4.5F
#define GUARD_DIG_REACH_TOL 1.0F
#define GUARD_ATTACK_REACH_TOL 1.5F

/* a dig may end after this share of the expected dig time, minus the slack */
#define GUARD_DIG_TIME_FACTOR 0.8F
#define GUARD_DIG_TIME_SLACK_MS 100

/* kick when more than GUARD_KICK_VIOLATIONS happen within the window */
#define GUARD_KICK_VIOLATIONS 20
#define GUARD_KICK_WINDOW_MS 10000

/* movement limits (blocks per second), about 1.4 times the game's real
 * speeds: walk 4.4, sprint 6.6, sprint-jump 7.2, fly 7.2 (vertical 8),
 * boat/minecart at most 8 */
#define GUARD_WALK_SPEED_MAX 10.0F
#define GUARD_FLY_SPEED_MAX 12.0F
#define GUARD_FLY_VSPEED_MAX 11.0F
#define GUARD_VEHICLE_SPEED_MAX 12.0F
/* distance budget always available, and how long unused budget is saved */
#define GUARD_MOVE_SLACK 1.0F
#define GUARD_ELAPSED_CAP_MS 1000
/* survival: highest rise above the last ground contact (jump 1.25 + step) */
#define GUARD_JUMP_RISE_MAX 1.9F
/* survival: longest time in the air without falling */
#define GUARD_AIRBORNE_MAX_MS 2000
/* the hitbox is shrunk by this before it is tested against blocks */
#define GUARD_COLLISION_EPS 0.05F
/* blocks between two collision samples on the way to a new position */
#define GUARD_SWEEP_STEP 0.3F
/* after a correction: packets farther away than this are still in flight */
#define GUARD_CORRECTION_RADIUS 1.0F
#define GUARD_CORRECTION_TIMEOUT_MS 1000
/* after a correction, far packets are in flight for at most this long;
 * later ones count: the client ignores the correction */
#define GUARD_CORRECTION_GRACE_MS 1500
/* the same after a server teleport (join, respawn, portal): the client may
 * be busy loading for a while */
#define GUARD_TELEPORT_GRACE_MS 5000
/* knockback velocity (blocks/tick) -> extra distance budget, and how long */
#define GUARD_KNOCKBACK_FACTOR 20.0F
#define GUARD_KNOCKBACK_MS 2000
/* a vehicle a player rides must be this close to the player */
#define GUARD_VEHICLE_RIDER_DIST 3.0F

/* player hitbox (blocks) and the eye height above the feet */
#define GUARD_PLAYER_WIDTH 0.6F
#define GUARD_PLAYER_HEIGHT 1.8F
#define GUARD_EYE_HEIGHT 1.62F

/* what struct guard_world.cell reports about a block */
#define GUARD_CELL_UNLOADED 1u  /* not loaded on the server: skip collision */
#define GUARD_CELL_LIQUID 2u    /* water or lava */
#define GUARD_CELL_CLIMBABLE 4u /* ladder, vine */

struct guard_world {
	void* ctx;
	/* collision boxes of block (x, y, z) in block-local coordinates (like
	 * blocks[]->getBoundingBox(info, true, out)); returns the count */
	int (*boxes)(void* ctx, int x, int y, int z, struct AABB* out, int max);
	unsigned (*cell)(void* ctx, int x, int y, int z); /* GUARD_CELL_* */
};

struct guard_move {
	float eye[3];
	bool flying;
	bool creative;
	bool riding;
};

enum guard_action {
	GUARD_DIG,
	GUARD_PLACE,
	GUARD_ATTACK,
	GUARD_IGNITE,
	GUARD_ITEM_USE,
	GUARD_ACTION_COUNT
};

enum guard_result {
	GUARD_OK,     /* accepted */
	GUARD_REJECT, /* violation: undo it on the client and count it */
	GUARD_DROP,   /* ignore silently (sent before a correction arrived) */
};

/* token bucket: `tokens` refills at the action's rate up to its burst */
struct guard_bucket {
	float tokens;
	uint32_t last_ms;
};

/* zero-initialise, then guard_reset() */
struct guard_player {
	bool started;

	/* last accepted eye position (server player position) and dimension */
	float eye[3];
	int dim;
	uint32_t eye_ms;

	/* distance budgets (blocks), refilled with time */
	float budget_h, budget_v;
	/* feet height of the last ground/liquid/ladder contact */
	float base_feet;
	/* highest feet height since the player last fell, and since when */
	float hover_feet;
	uint32_t hover_ms;
	/* knockback bonus budget and when it ends */
	float knock_bonus;
	uint32_t knock_until_ms;
	/* waiting for the client to arrive at `eye` after a correction or a
	 * server teleport; correction_counts: a rejected move, not a teleport */
	bool correcting;
	bool correction_counts;
	uint32_t correction_ms;       /* correction last sent */
	uint32_t correction_start_ms; /* correction first sent */

	/* block the current dig started on */
	bool dig_active;
	int dig_x, dig_y, dig_z;
	uint32_t dig_start_ms;

	struct guard_bucket buckets[GUARD_ACTION_COUNT];

	/* times of the most recent violations (ring buffer) */
	uint32_t violations[GUARD_KICK_VIOLATIONS + 1];
	int violation_count; /* entries in use, at most the buffer size */
	int violation_next;
};

/* (Re)start the guard for a player the server just placed at `eye`: on join
 * and after every move the server makes itself (respawn, portal, ...). */
void guard_reset(struct guard_player* g, const float eye[3], int dim,
				 uint32_t now_ms);

/* is `target` within GUARD_REACH + tolerance of the last accepted eye? */
bool guard_in_reach(const struct guard_player* g, const float target[3],
					float tolerance);

/* takes one token of the action's bucket; false if the rate is exceeded */
bool guard_rate(struct guard_player* g, enum guard_action a, uint32_t now_ms);

void guard_dig_start(struct guard_player* g, int x, int y, int z,
					 uint32_t now_ms);

/* the client says block (x, y, z) is broken. expected_delay_ms is the dig
 * time for this block and the held tool (0 in creative, < 0 unbreakable). */
enum guard_result guard_dig_finish(struct guard_player* g, int x, int y, int z,
								   int expected_delay_ms, uint32_t now_ms);

/* Checks a position update. GUARD_OK: accepted, it is the new `eye`.
 * GUARD_REJECT: violation, send `eye` back to the client (teleport).
 * GUARD_DROP: sent before the client got a correction/teleport, ignore. */
enum guard_result guard_check_move(struct guard_player* g,
								   const struct guard_world* w,
								   const struct guard_move* m,
								   uint32_t now_ms);

/* last accepted eye position */
void guard_accepted_eye(const struct guard_player* g, float out[3]);

/* Call before each position update. GUARD_OK: nothing to do. Otherwise the
 * client has not arrived at `eye` for GUARD_CORRECTION_TIMEOUT_MS: send it
 * again; GUARD_REJECT means it also counts as a violation (the client
 * ignores a correction), GUARD_DROP not (a slow server teleport). */
enum guard_result guard_correction_due(struct guard_player* g,
									   uint32_t now_ms);

/* the server pushed the player with velocity `vel` (blocks per tick) */
void guard_knockback(struct guard_player* g, const float vel[3],
					 uint32_t now_ms);

/* records a violation; true when the kick threshold is exceeded */
bool guard_violation(struct guard_player* g, uint32_t now_ms);

#endif
