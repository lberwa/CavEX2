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

/* records a violation; true when the kick threshold is exceeded */
bool guard_violation(struct guard_player* g, uint32_t now_ms);

#endif
