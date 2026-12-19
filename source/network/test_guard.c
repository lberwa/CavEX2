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


/* ------------------------------------------------------------- movement */

/* fake world: stone floor at y <= 63, a stone wall at x = 5 (y 64..70,
 * z -10..10), a water pool x 20..29 / z 0..9 / y 54..63 (no floor
 * there), a ladder column at x = 40 / z = 0, everything at x >= 100 is
 * "unloaded" (but would be solid) */
static bool fw_solid(int x, int y, int z) {
	if(x >= 100)
		return true;
	if(x >= 20 && x <= 29 && z >= 0 && z <= 9 && y >= 54 && y <= 63)
		return false;
	if(y <= 63)
		return true;
	if(x == 5 && y >= 64 && y <= 70 && z >= -10 && z <= 10)
		return true;
	return false;
}

/* a bed (0.5625 high) at x = -71, y = 64, z = 0 */
static int fw_boxes(void* ctx, int x, int y, int z, struct AABB* out,
					int max) {
	(void)ctx;
	if(x == -71 && y == 64 && z == 0 && max >= 1) {
		*out = (struct AABB) {0, 0, 0, 1, 0.5625F, 1};
		return 1;
	}
	if(!fw_solid(x, y, z) || max < 1)
		return 0;
	*out = (struct AABB) {0, 0, 0, 1, 1, 1};
	return 1;
}

static unsigned fw_cell(void* ctx, int x, int y, int z) {
	(void)ctx;
	if(x >= 100)
		return GUARD_CELL_UNLOADED;
	if(x >= 20 && x <= 29 && z >= 0 && z <= 9 && y >= 54 && y <= 63)
		return GUARD_CELL_LIQUID;
	if(x == 40 && z == 0 && y >= 64 && y <= 80)
		return GUARD_CELL_CLIMBABLE;
	return 0;
}

static const struct guard_world fw = {NULL, fw_boxes, fw_cell};

#define EYE 1.62F
static uint32_t now;

static void place(float x, float feet, float z) {
	memset(&g, 0, sizeof(g));
	now = 1000;
	guard_reset(&g, (float[3]) {x, feet + EYE, z}, 0, now);
	/* the client confirms the server position */
	guard_check_move(&g, &fw,
					 &(struct guard_move) {.eye = {x, feet + EYE, z}}, now);
}

static enum guard_result step(float x, float feet, float z, uint32_t dt,
							  bool flying, bool creative) {
	now += dt;
	return guard_check_move(&g, &fw,
							&(struct guard_move) {.eye = {x, feet + EYE, z},
												  .flying = flying,
												  .creative = creative},
							now);
}

/* number of non-OK results while walking/jumping/falling along a path */
static int bad;
static void walk(float* x, float* feet, float z, float dx, int ticks) {
	for(int i = 0; i < ticks; i++) {
		*x += dx;
		if(step(*x, *feet, z, 50, false, false) != GUARD_OK)
			bad++;
	}
}

static void test_move_honest(void) {
	float x, feet;

	/* jumping onto a bed: the straight line between two samples cuts its
	 * corner, the client's own path went up first */
	place(-69.5F, 64, 0.5F);
	bad = 0;
	if(step(-69.65F, 64.42F, 0.5F, 50, false, false) != GUARD_OK)
		bad++;
	if(step(-69.85F, 64.75F, 0.5F, 50, false, false) != GUARD_OK)
		bad++;
	if(step(-70.05F, 64.5625F, 0.5F, 50, false, false) != GUARD_OK)
		bad++;
	/* walking on it and stepping down on the far side */
	x = -70.05F, feet = 64.5625F;
	walk(&x, &feet, 0.5F, -0.2F, 4);
	if(step(-71.45F, 64.3F, 0.5F, 50, false, false) != GUARD_OK)
		bad++;
	if(step(-71.65F, 64.0F, 0.5F, 50, false, false) != GUARD_OK)
		bad++;
	CHECK(bad == 0, "move_bed_ok: %d bad", bad);

	/* but no walking straight through it at floor height */
	place(-69.5F, 64, 0.5F);
	CHECK(step(-70.2F, 64, 0.5F, 50, false, false) == GUARD_REJECT,
		  "move_into_bed_rejected");

	place(0.5F, 64, 0.5F);
	bad = 0;
	x = 0.5F, feet = 64;
	walk(&x, &feet, 0.5F, -0.22F, 40);
	CHECK(bad == 0, "move_walk_ok: %d bad", bad);

	/* sprint-jumping: 0.36 blocks/tick, real jump arcs */
	place(-50.5F, 64, 0.5F);
	bad = 0;
	x = -50.5F;
	for(int j = 0; j < 6; j++) {
		float vy = 0.42F;
		feet = 64;
		for(int t = 0; t < 12; t++) {
			feet += vy;
			vy = (vy - 0.08F) * 0.98F;
			if(feet < 64)
				feet = 64;
			x -= 0.36F;
			if(step(x, feet, 0.5F, 50, false, false) != GUARD_OK)
				bad++;
		}
	}
	CHECK(bad == 0, "move_sprint_jump_ok: %d bad", bad);

	/* frozen for 800 ms, then 16 queued sprint positions at once */
	place(-30.5F, 64, 0.5F);
	bad = 0;
	x = -30.5F;
	feet = 64;
	walk(&x, &feet, 0.5F, -0.3F, 10);
	now += 800;
	for(int i = 0; i < 16; i++) {
		x -= 0.33F;
		if(step(x, feet, 0.5F, 0, false, false) != GUARD_OK)
			bad++;
	}
	CHECK(bad == 0, "move_burst_after_lag_ok: %d bad", bad);

	/* a long fall with real gravity */
	place(-80.5F, 200, 0.5F);
	bad = 0;
	feet = 200;
	float vy = 0;
	while(feet > 64) {
		vy = (vy - 0.08F) * 0.98F;
		feet += vy;
		if(feet < 64)
			feet = 64;
		if(step(-80.5F, feet, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	}
	for(int i = 0; i < 40; i++)
		if(step(-80.5F, 64, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	CHECK(bad == 0, "move_long_fall_ok: %d bad", bad);

	/* swimming up from the bottom of the pool */
	place(24.5F, 54, 4.5F);
	bad = 0;
	for(feet = 54; feet < 63; feet += 0.1F)
		if(step(24.5F, feet, 4.5F, 50, false, false) != GUARD_OK)
			bad++;
	CHECK(bad == 0, "move_swim_up_ok: %d bad", bad);

	/* climbing a ladder 10 blocks */
	place(40.5F, 64, 0.5F);
	bad = 0;
	for(feet = 64; feet < 74; feet += 0.15F)
		if(step(40.5F, feet, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	CHECK(bad == 0, "move_ladder_up_ok: %d bad", bad);

	/* creative flight: up 20 blocks, then fast forward */
	place(-120.5F, 64, 20.5F);
	bad = 0;
	x = -120.5F;
	for(feet = 64; feet < 84; feet += 0.4F)
		if(step(x, feet, 20.5F, 50, true, true) != GUARD_OK)
			bad++;
	for(int i = 0; i < 60; i++) {
		x -= 0.5F;
		if(step(x, feet, 20.5F, 50, true, true) != GUARD_OK)
			bad++;
	}
	CHECK(bad == 0, "move_creative_fly_ok: %d bad", bad);

	/* standing on the very edge of the wall top for 3 s (bridging): the
	 * hitbox overlaps the wall block x = 5 by only 0.03, below is air */
	place(6.27F, 71, 0.5F);
	bad = 0;
	for(int i = 0; i < 60; i++)
		if(step(6.27F, 71, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	CHECK(bad == 0, "move_stand_on_edge_ok: %d bad", bad);

	/* walking into a region the host has not loaded (would be solid) */
	place(98.5F, 64, 0.5F);
	bad = 0;
	x = 98.5F;
	feet = 64;
	walk(&x, &feet, 0.5F, 0.2F, 20);
	CHECK(bad == 0, "move_unloaded_skips_collision: %d bad", bad);
}

static void test_move_cheats(void) {
	place(0.5F, 64, 0.5F);
	CHECK(step(50.5F, 64, 0.5F, 50, false, false) == GUARD_REJECT,
		  "move_teleport_rejected");

	place(-10.5F, 64, 0.5F);
	bool rejected = false;
	float x = -10.5F;
	for(int i = 0; i < 40 && !rejected; i++) {
		x -= 1.0F;
		rejected = step(x, 64, 0.5F, 50, false, false) == GUARD_REJECT;
	}
	CHECK(rejected, "move_speed_hack_rejected");

	place(0.5F, 64, 0.5F);
	CHECK(step(0.6F, 64, 0.5F, 50, true, false) == GUARD_REJECT,
		  "move_survival_flying_flag_rejected");

	/* the server put the player 3 blocks up in the air; it never falls */
	place(-20.5F, 67, 0.5F);
	rejected = false;
	for(int i = 0; i < 50 && !rejected; i++)
		rejected = step(-20.5F, 67, 0.5F, 50, false, false) == GUARD_REJECT;
	CHECK(rejected, "move_survival_hover_rejected");

	place(-25.5F, 64, 0.5F);
	rejected = false;
	for(float feet = 64; feet < 67 && !rejected; feet += 0.2F)
		rejected = step(-25.5F, feet, 0.5F, 50, false, false) == GUARD_REJECT;
	CHECK(rejected, "move_fly_up_rejected");

	place(4.0F, 64, 0.5F);
	CHECK(step(4.2F, 64, 0.5F, 50, false, false) == GUARD_OK,
		  "walk up to the wall");
	CHECK(step(5.5F, 64, 0.5F, 200, false, false) == GUARD_REJECT,
		  "move_into_wall_rejected");

	place(4.6F, 64, 0.5F);
	CHECK(step(6.4F, 64, 0.5F, 250, false, false) == GUARD_REJECT,
		  "move_through_wall_rejected");
}

static void test_move_corrections(void) {
	/* the server teleports; packets from the old place are still coming */
	place(0.5F, 64, 0.5F);
	guard_reset(&g, (float[3]) {300.5F - 200.0F, 64 + EYE, 300.5F}, 0, now);
	int dropped = 0, due = 0;
	for(int i = 0; i < 5; i++) {
		now += 50;
		if(guard_correction_due(&g, now) != GUARD_OK)
			due++;
		dropped += guard_check_move(&g, &fw,
									&(struct guard_move) {
										.eye = {0.5F + 0.1F * i, 64 + EYE, 0.5F}},
									now)
				== GUARD_DROP ?
			1 :
			0;
	}
	CHECK(dropped == 5, "move_after_reset_old_packets_dropped: %d dropped",
		  dropped);
	CHECK(due == 0, "no correction due within 1 s");
	CHECK(step(100.5F, 64, 300.5F, 50, false, false) == GUARD_OK,
		  "the client arrives at the new place");

	/* a client that ignores a correction: re-sent and counted once a second */
	place(0.5F, 64, 0.5F);
	CHECK(step(50.5F, 64, 0.5F, 50, false, false) == GUARD_REJECT,
		  "teleport rejected");
	int counted = 0;
	for(int i = 0; i < 60; i++) {
		now += 50;
		if(guard_correction_due(&g, now) == GUARD_REJECT)
			counted++;
		guard_check_move(&g, &fw,
						 &(struct guard_move) {.eye = {50.5F, 64 + EYE, 0.5F}},
						 now);
	}
	/* resent at 1, 2, 3 s; counted only after the grace (2 and 3 s) */
	CHECK(counted == 2, "move_correction_timeout_counts_after_grace: %d",
		  counted);

	/* a client that keeps ignoring the correction: after the grace time
	 * every packet counts, so it reaches the kick limit within seconds */
	place(0.5F, 64, 0.5F);
	step(50.5F, 64, 0.5F, 50, false, false);
	int rejects = 0, early = 0;
	for(int i = 1; i <= 60; i++) {
		now += 50;
		guard_correction_due(&g, now); /* like the server, every packet */
		enum guard_result r = guard_check_move(
			&g, &fw, &(struct guard_move) {.eye = {50.5F, 64 + EYE, 0.5F}},
			now);
		if(r == GUARD_REJECT) {
			rejects++;
			if(i * 50 <= GUARD_CORRECTION_GRACE_MS)
				early++;
		}
	}
	CHECK(early == 0, "move_correction_grace: %d counted in the grace time",
		  early);
	CHECK(rejects > GUARD_KICK_VIOLATIONS,
		  "move_ignored_correction_counts: %d rejects in 3 s", rejects);

	/* a server teleport that takes long is re-sent but never counted */
	place(0.5F, 64, 0.5F);
	guard_reset(&g, (float[3]) {-200.5F, 64 + EYE, 0.5F}, 0, now);
	int resent = 0;
	counted = 0;
	for(int i = 0; i < 60; i++) {
		now += 50;
		enum guard_result r = guard_correction_due(&g, now);
		resent += r != GUARD_OK ? 1 : 0;
		counted += r == GUARD_REJECT ? 1 : 0;
	}
	CHECK(resent == 3 && counted == 0,
		  "slow server teleport: %d resent, %d counted", resent, counted);

	/* a client that never arrives after a server teleport (join, respawn,
	 * slow portal over a relay): its packets are dropped and the teleport
	 * re-sent, but it never counts - ignoring it gains nothing */
	place(0.5F, 64, 0.5F);
	guard_reset(&g, (float[3]) {-200.5F, 64 + EYE, 0.5F}, 0, now);
	int early_rej = 0, late_rej = 0;
	uint32_t t0 = now;
	for(int i = 0; i < 160; i++) {
		now += 50;
		guard_correction_due(&g, now);
		enum guard_result r = guard_check_move(
			&g, &fw, &(struct guard_move) {.eye = {0.5F, 64 + EYE, 0.5F}}, now);
		if(r == GUARD_REJECT) {
			if(now - t0 <= 5000)
				early_rej++;
			else
				late_rej++;
		}
	}
	CHECK(early_rej == 0 && late_rej == 0,
		  "move_teleport_never_counts: %d early, %d late", early_rej, late_rej);

	/* riding a minecart: the rider's hitbox reaches into the block below
	 * the rail (feet 0.52 under the rail), no wall check while riding */
	place(-140.5F, 64, 0.5F);
	bad = 0;
	float x = -140.5F;
	for(int i = 0; i < 40; i++) {
		x -= 0.35F;
		now += 50;
		if(guard_check_move(&g, &fw,
							&(struct guard_move) {.eye = {x, 63.48F + EYE, 0.5F},
												  .riding = true},
							now)
		   != GUARD_OK)
			bad++;
	}
	CHECK(bad == 0, "move_minecart_ok: %d bad", bad);

	/* riding: a refused move is counted, but the rider is not sent into a
	 * correction it can never complete (it sits on the moving vehicle) */
	now += 50;
	CHECK(guard_check_move(&g, &fw,
						   &(struct guard_move) {.eye = {x - 30, 63.48F + EYE, 0.5F},
												 .riding = true},
						   now)
			  == GUARD_REJECT,
		  "riding teleport rejected");
	now += 50;
	CHECK(guard_check_move(&g, &fw,
						   &(struct guard_move) {.eye = {x - 0.35F, 63.48F + EYE, 0.5F},
												 .riding = true},
						   now)
			  == GUARD_OK,
		  "move_riding_reject_no_correction");

	/* standing above a region the host has not loaded: no hover flag */
	place(110.5F, 70, 0.5F);
	bad = 0;
	for(int i = 0; i < 60; i++)
		if(step(110.5F, 70, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	CHECK(bad == 0, "move_unloaded_ground_ok: %d bad", bad);

	/* explosion knockback: thrown 6 blocks in 0.5 s */
	place(-60.5F, 64, 0.5F);
	guard_knockback(&g, (float[3]) {-1.5F, 0.6F, 0}, now);
	bad = 0;
	x = -60.5F;
	float feet = 64, vy = 0.6F;
	for(int i = 0; i < 10; i++) {
		x -= 0.6F;
		feet += vy;
		vy = (vy - 0.08F) * 0.98F;
		if(feet < 64)
			feet = 64;
		if(step(x, feet, 0.5F, 50, false, false) != GUARD_OK)
			bad++;
	}
	CHECK(bad == 0, "move_knockback_ok: %d bad", bad);
}

int main(void) {
	test_reach();
	test_dig();
	test_rate();
	test_kick();
	test_move_honest();
	test_move_cheats();
	test_move_corrections();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#endif
