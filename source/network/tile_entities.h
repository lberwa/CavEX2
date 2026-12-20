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

#ifndef TILE_ENTITIES_H
#define TILE_ENTITIES_H

/* Block entities as Minecraft b1.7.3 keeps them in a chunk's
 * Level.TileEntities: "Chest" and "Trap" (dispenser) with Items, "Furnace"
 * with BurnTime, CookTime and Items, "Sign" with Text1..Text4; every entry
 * with id, x, y, z. Items: {Slot b, id s, Damage s, Count b}, empty slots
 * left out. Other block entities are skipped when reading. No game state
 * here: the server maps these to its tables. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../cNBT/nbt.h"

#define TE_ITEMS_MAX 54	 /* a CavEX iron chest; b1.7.3's chest has 27 */
#define TE_SIGN_LINES 4
#define TE_SIGN_LINE 16 /* 15 characters and the end */

enum te_kind {
	TE_CHEST,
	TE_FURNACE,
	TE_SIGN,
	TE_DISPENSER,
};

struct te_item {
	uint16_t id; /* 0: empty slot */
	uint16_t damage;
	uint8_t count;
};

struct tile_entity {
	enum te_kind kind;
	int32_t x, y, z;
	uint8_t slots; /* chest 27 (54: iron chest), furnace 3, dispenser 9 */
	struct te_item items[TE_ITEMS_MAX];
	int16_t burn_time, cook_time;		  /* furnace */
	char text[TE_SIGN_LINES][TE_SIGN_LINE]; /* sign */
};

struct te_list {
	struct tile_entity* items;
	size_t count, cap;
};

bool te_list_add(struct te_list* l, const struct tile_entity* t);
void te_list_free(struct te_list* l);

/* adds the entries of a Level.TileEntities list (NULL: none) to out */
void te_read(nbt_node* list, struct te_list* out);
/* the TAG_List "TileEntities" for a chunk, built with malloc (free it with
 * te_nbt_free); NULL if out of memory */
nbt_node* te_build(const struct te_list* l);
/* frees a tree built here (names and strings included) */
void te_nbt_free(nbt_node* node);

#endif
