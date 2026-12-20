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

#ifndef DYE_H
#define DYE_H

#include <stdint.h>

/* The kinds of dye (item 351), its damage value as in b1.7.3. */
enum dye_kind {
	DYE_INK_SAC = 0,
	DYE_ROSE_RED = 1,
	DYE_CACTUS_GREEN = 2,
	DYE_COCOA_BEANS = 3,
	DYE_LAPIS_LAZULI = 4,
	DYE_BONE_MEAL = 15,
	DYE_KINDS = 16,
};

static inline const char* dye_name(unsigned kind) {
	static const char* const names[DYE_KINDS] = {
		"Ink Sac",		"Rose Red",		  "Cactus Green", "Cocoa Beans",
		"Lapis Lazuli", "Purple Dye",	  "Cyan Dye",	  "Light Gray Dye",
		"Gray Dye",		"Pink Dye",		  "Lime Dye",	  "Dandelion Yellow",
		"Light Blue Dye", "Magenta Dye", "Orange Dye",	  "Bone Meal",
	};
	return names[kind < DYE_KINDS ? kind : 0];
}

/* the tile in items.png: b1.7.3 puts kind d (d % 8) rows below and (d / 8)
 * columns right of the ink sac at (14, 4) */
static inline void dye_tile(unsigned kind, int* x, int* y) {
	if(kind >= DYE_KINDS)
		kind = 0;
	*x = 14 + (int)(kind / 8);
	*y = 4 + (int)(kind % 8);
}

/* CavEX once had lapis lazuli and cocoa beans as items of their own (426,
 * 427); b1.7.3 has them as dye kinds. Turns such an item read from a save
 * into the dye, leaves every other item as it is. */
static inline void dye_from_legacy(uint16_t* id, uint16_t* damage) {
	if(*id == 426) {
		*id = 351;
		*damage = DYE_LAPIS_LAZULI;
	} else if(*id == 427) {
		*id = 351;
		*damage = DYE_COCOA_BEANS;
	}
}

#endif
