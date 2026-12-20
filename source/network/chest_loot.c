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

#include "../item/items.h"
#include "chest_loot.h"

const struct chest_loot_entry chest_loot_table[CHEST_LOOT_KINDS] = {
	{ITEM_BREAD, 1, 3, 12},
	{ITEM_APPLE, 1, 3, 10},
	{ITEM_WHEAT, 1, 5, 8},
	{ITEM_STRING, 1, 6, 10},
	{ITEM_COAL, 2, 8, 10},
	{ITEM_IRON, 1, 4, 10},
	{ITEM_GUNPOWDER, 1, 4, 8},
	{ITEM_REDSTONE, 2, 6, 6},
	{ITEM_GOLD, 1, 4, 6},
	{ITEM_BUCKET, 1, 1, 3},
	{ITEM_EMERALD, 1, 3, 3},
	{ITEM_SADDLE, 1, 1, 2},
	{ITEM_DIAMOND, 1, 2, 2},
	{ITEM_APPLE_GOLDEN, 1, 1, 1},
};


/* splitmix64: a small, good generator from one 64 bit state */
static uint64_t next(uint64_t* state) {
	uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
	return z ^ (z >> 31);
}

/* 0 .. n - 1 */
static unsigned below(uint64_t* state, unsigned n) {
	return (unsigned)(next(state) % n);
}

int chest_loot_kind_of(uint16_t id) {
	for(int k = 0; k < CHEST_LOOT_KINDS; k++)
		if(chest_loot_table[k].id == id)
			return k;
	return -1;
}

void chest_loot_fill(uint64_t seed, int x, int y, int z,
					 struct te_item out[CHEST_LOOT_SLOTS]) {
	memset(out, 0, sizeof(struct te_item) * CHEST_LOOT_SLOTS);

	uint64_t state = seed ^ 0x4C4F4F54ULL; /* "LOOT" */
	state ^= (uint64_t)(uint32_t)x * 0x9E3779B1ULL;
	state ^= (uint64_t)(uint32_t)y << 40;
	state ^= (uint64_t)(uint32_t)z * 0x85EBCA77C2B2AE63ULL;
	next(&state);

	unsigned total = 0;
	for(int k = 0; k < CHEST_LOOT_KINDS; k++)
		total += chest_loot_table[k].weight;

	unsigned stacks = CHEST_LOOT_MIN_STACKS
		+ below(&state, CHEST_LOOT_MAX_STACKS - CHEST_LOOT_MIN_STACKS + 1);
	for(unsigned s = 0; s < stacks; s++) {
		unsigned pick = below(&state, total);
		int k = 0;
		while(pick >= chest_loot_table[k].weight) {
			pick -= chest_loot_table[k].weight;
			k++;
		}
		const struct chest_loot_entry* e = &chest_loot_table[k];

		/* a free slot (there are far more slots than stacks) */
		unsigned slot = below(&state, CHEST_LOOT_SLOTS);
		while(out[slot].id)
			slot = (slot + 1) % CHEST_LOOT_SLOTS;

		out[slot].id = e->id;
		out[slot].count
			= (uint8_t)(e->min + below(&state, (unsigned)(e->max - e->min + 1)));
	}
}
