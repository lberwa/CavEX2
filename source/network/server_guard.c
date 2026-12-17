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
	[GUARD_ATTACK] = {8.0F, 10.0F},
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
