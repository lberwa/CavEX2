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

#ifndef BLOCK_POS_H
#define BLOCK_POS_H

#include <stdbool.h>

/* The position of a block that has server side state (chest contents, a
 * furnace, a pressed button ...). dim is the world: 0 Overworld, 1 Nether
 * (WDIM_IDX), so the same coordinates in both worlds are different blocks.
 * A table entry is free while y < 0 (tables are cleared with memset -1). */
struct complex_block_pos {
	int x, y, z;
	int dim;
};

static inline struct complex_block_pos cbpos(int dim, int x, int y, int z) {
	return (struct complex_block_pos) {.x = x, .y = y, .z = z, .dim = dim};
}

static inline bool cbpos_is(const struct complex_block_pos* p, int dim, int x,
							int y, int z) {
	return p->y >= 0 && p->x == x && p->y == y && p->z == z && p->dim == dim;
}

/* index of the entry for that block, or -1 */
static inline int cbpos_find(const struct complex_block_pos* table, int n,
							 int dim, int x, int y, int z) {
	for(int i = 0; i < n; i++)
		if(cbpos_is(&table[i], dim, x, y, z))
			return i;
	return -1;
}

/* index of the first free entry, or -1 */
static inline int cbpos_free(const struct complex_block_pos* table, int n) {
	for(int i = 0; i < n; i++)
		if(table[i].y < 0)
			return i;
	return -1;
}

/* the entry of that block if there is one, else the first free one, else -1 */
static inline int cbpos_free_or_at(const struct complex_block_pos* table, int n,
								   int dim, int x, int y, int z) {
	int i = cbpos_find(table, n, dim, x, y, z);
	return i >= 0 ? i : cbpos_free(table, n);
}

#endif
