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

#ifndef CHEST_LOOT_H
#define CHEST_LOOT_H

#include <stdbool.h>
#include <stdint.h>

#include "tile_entities.h"

/* The loot of a chest the world generator places: a few random stacks of a
 * random kind and amount, rare things less often, in random slots. */

#define CHEST_LOOT_SLOTS 27
#define CHEST_LOOT_MIN_STACKS 2
#define CHEST_LOOT_MAX_STACKS 7

struct chest_loot_entry {
	uint16_t id;
	uint8_t min, max; /* amount of a stack */
	uint8_t weight;	  /* how often, relative to the others */
};

#define CHEST_LOOT_KINDS 14

extern const struct chest_loot_entry chest_loot_table[CHEST_LOOT_KINDS];

/* the loot of the chest at (x, y, z) in the world with this seed (the same
 * chest always gets the same); out: the chest's 27 slots */
void chest_loot_fill(uint64_t seed, int x, int y, int z,
					 struct te_item out[CHEST_LOOT_SLOTS]);
/* the index in chest_loot_table of an item id, -1 if it is no loot */
int chest_loot_kind_of(uint16_t id);

#endif
