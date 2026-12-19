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

#ifndef PLATFORM_MII_RENDER_H
#define PLATFORM_MII_RENDER_H

/* Round Miis in the place of the player model. Only the Wii draws them
 * (MiiKit, with the Mii faces from the Wii's NAND or sd:/mii/RFL_Res.dat);
 * elsewhere, or without the faces, nothing is drawn and the caller draws
 * the skin. Main thread only. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* plain arrays (as cglm's mat4 and vec3): MiiKit has a vec3 of its own */

#define MII_RENDER_LEN 74 /* = SKIN_MII_LEN */

/* true if this console can draw Miis (loads the faces on the first call) */
bool mii_render_available(void);

/* the finished Mii for consoles without the faces (game/mii_parts.h);
 * *blob is malloc'd. Only where Miis are built (the Wii), else false. */
bool mii_render_export(const uint8_t* mii, uint8_t** blob, size_t* len);

/* the finished Mii from a Wii (game/mii_parts.h), for platforms that
 * cannot build Miis themselves (the PC); copied. Ignored elsewhere. */
void mii_render_set_parts(const uint8_t* mii, const uint8_t* blob, size_t len);

/* builds the Mii now (about 0.1 s), not in the middle of a frame */
void mii_render_prepare(const uint8_t* mii);

/* Draws the Mii (MII_RENDER_LEN bytes) like render_model_player draws the
 * player: the same mv, model units (pixels), feet at y = -28, the top at
 * y = 4, facing +Z, every Mii that tall. Angles in degrees as the player
 * model takes them (arm_right with the held item's raise in it). hand: the
 * right shoulder, for the held item. false: not drawn (draw the skin). */
bool mii_render_player(const uint8_t* mii, float mv[4][4], float head_pitch,
					   float head_yaw, float foot_angle, float arm_left,
					   float arm_right, float hand[3]);

#endif
