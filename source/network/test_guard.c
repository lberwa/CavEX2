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

/* Tests of the server guard (plausibility checks for remote clients). */

/* built only as the test_guard program (the Wii build takes every .c file of
 * this directory) */
#ifdef GUARD_TESTING

#include <stdio.h>
#include <string.h>

#include "server_guard.h"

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

static struct guard_player g;

static void fresh(uint32_t now) {
	memset(&g, 0, sizeof(g));
	guard_reset(&g, (float[3]) {0.5F, 65.62F, 0.5F}, 0, now);
}

static void test_reach(void) {
	fresh(0);
	CHECK(guard_in_reach(&g, (float[3]) {4.5F, 65.5F, 0.5F},
						 GUARD_DIG_REACH_TOL),
		  "reach_ok: block 4 blocks away");
	CHECK(!guard_in_reach(&g, (float[3]) {8.5F, 65.5F, 0.5F},
						  GUARD_DIG_REACH_TOL),
		  "reach_far: block 8 blocks away");
}

static void test_dig(void) {
	/* stone with a wooden pickaxe: 750 ms, at least 500 ms needed */
	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 0);
	CHECK(guard_dig_finish(&g, 1, 64, 1, 750, 300) == GUARD_REJECT,
		  "dig_too_fast");

	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 0);
	CHECK(guard_dig_finish(&g, 1, 64, 1, 750, 520) == GUARD_OK, "dig_in_time");

	fresh(0);
	CHECK(guard_dig_finish(&g, 1, 64, 1, 750, 5000) == GUARD_REJECT,
		  "dig_no_start");

	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 0);
	CHECK(guard_dig_finish(&g, 2, 64, 1, 750, 5000) == GUARD_REJECT,
		  "dig_other_block");

	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 0);
	CHECK(guard_dig_finish(&g, 1, 64, 1, -1, 10000) == GUARD_REJECT,
		  "dig_unbreakable");

	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 100);
	CHECK(guard_dig_finish(&g, 1, 64, 1, 0, 100) == GUARD_OK,
		  "dig_creative_instant");

	/* a finish uses up the start */
	fresh(0);
	guard_dig_start(&g, 1, 64, 1, 0);
	guard_dig_finish(&g, 1, 64, 1, 0, 0);
	CHECK(guard_dig_finish(&g, 1, 64, 1, 0, 10) == GUARD_REJECT,
		  "dig_finish_twice");
}

static void test_rate(void) {
	fresh(0);
	int allowed = 0;
	for(uint32_t t = 0; t < 10000; t += 250)
		allowed += guard_rate(&g, GUARD_DIG, t) ? 1 : 0;
	CHECK(allowed == 40, "rate_dig_honest: %d of 40", allowed);

	fresh(0);
	allowed = 0;
	for(int i = 0; i < 100; i++)
		allowed += guard_rate(&g, GUARD_DIG, 1000) ? 1 : 0;
	CHECK(allowed == 8, "rate_dig_flood: %d allowed, expected 8", allowed);

	/* the buckets are separate */
	CHECK(guard_rate(&g, GUARD_PLACE, 1000), "place has its own bucket");
}

static void test_kick(void) {
	fresh(0);
	bool kick = false;
	for(int i = 0; i < 20; i++)
		kick |= guard_violation(&g, 1000 + i * 400);
	CHECK(!kick, "kick_threshold: 20 violations are tolerated");
	CHECK(guard_violation(&g, 9500), "kick_threshold: the 21st kicks");

	fresh(0);
	kick = false;
	for(int i = 0; i < 20; i++)
		kick |= guard_violation(&g, 1000 + i * 100);
	kick |= guard_violation(&g, 1000 + 19 * 100 + 11000);
	CHECK(!kick, "kick_window: old violations expire");
}

int main(void) {
	test_reach();
	test_dig();
	test_rate();
	test_kick();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#endif
