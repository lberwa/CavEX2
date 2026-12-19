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

#ifndef SKIN_BUILDER_H
#define SKIN_BUILDER_H

/* The skin builder's templates: part images (64x32, skin layout) are laid
 * over each other; grey pixels of colourable categories are tinted with the
 * chosen palette colour. Hair, beard and glasses have "none" as option 0.
 * All parts are in one file, 64 pixels wide: the categories in enum order,
 * one part below the other, each category ended by a fully transparent
 * 64x32 slot ("none" is not stored). The decoded file is only kept in RAM
 * between skin_parts_load and skin_parts_free (8 KiB per slot). */

#include <stdbool.h>
#include <stdint.h>

#include "skin.h"

#define SKIN_PALETTE_SIZE 12

/* returns the number of parts found (0: no or a bad file) */
int skin_parts_load(const char* file);
void skin_parts_free(void);
/* options of a category (>= 1, includes "none" where allowed) */
int skin_parts_count(enum skin_cat c);
/* colours of a category, 0 = the category is not coloured */
int skin_palette_count(enum skin_cat c);
/* colour i of a category's palette; false if there is none */
bool skin_palette_color(enum skin_cat c, int i, uint8_t rgb[3]);
/* UI label */
const char* skin_cat_name(enum skin_cat c);

void skin_recipe_default(struct skin_recipe* r);
void skin_recipe_random(struct skin_recipe* r, uint32_t seed);
/* the fallback skin of a Mii (SKIN_MII_LEN bytes): its skin, hair, eye and
 * favourite colours (as the top), beard and glasses */
void skin_recipe_from_mii(const uint8_t* mii, struct skin_recipe* r);
/* rgba: SKIN_W * SKIN_H * 4 bytes; out-of-range choices count as 0 */
void skin_compose(const struct skin_recipe* r, uint8_t* rgba);

#endif
