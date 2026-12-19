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

#ifdef PLATFORM_WII
/* before any system header: -std=c99 hides usleep, and MiiKit uses the GNU
 * asm keyword */
#define _DEFAULT_SOURCE
#define asm __asm__
#endif

#include "mii_render.h"

#if defined(PLATFORM_WII)
#include "wii/mii_render.c"
#elif defined(PLATFORM_PC) && !defined(CAVEX_HEADLESS)
#include "pc/mii_render.c"
#else
/* no round Miis on this platform: the skin is drawn */
bool mii_render_available(void) {
	return false;
}

void mii_render_prepare(const uint8_t* mii) { }

void mii_render_set_parts(const uint8_t* mii, const uint8_t* blob, size_t len) {
}

bool mii_render_export(const uint8_t* mii, uint8_t** blob, size_t* len) {
	return false;
}

bool mii_render_player(const uint8_t* mii, float mv[4][4], float head_pitch,
					   float head_yaw, float foot_angle, float arm_left,
					   float arm_right, float hand[3]) {
	return false;
}
#endif
