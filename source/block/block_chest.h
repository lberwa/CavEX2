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

#ifndef BLOCK_CHEST_H
#define BLOCK_CHEST_H

#include <stdbool.h>

/* chest metadata: bits 0-1 facing, then the halves of a double chest: the
 * right half sits at the left one + chest_pair_offset(facing). Every half
 * owns 27 slots of the server's chest table, as b1.7.3's chests do; a
 * double chest's window joins them, the half with the lower x / z first. */
#define CHEST_DOUBLE_LEFT 0x04
#define CHEST_DOUBLE_RIGHT 0x08
#define CHEST_DOUBLE_MASK (CHEST_DOUBLE_LEFT | CHEST_DOUBLE_RIGHT)

struct server_local;

/* dim is the world: 0 Overworld, 1 Nether (complex_block_pos.dim) */
/* the chest table entry at (x, y, z), -1 if none */
int chest_entry_at(struct server_local* s, int dim, int x, int y, int z);
/* a new empty entry at (x, y, z), -1 if the table is full */
int chest_entry_new(struct server_local* s, int dim, int x, int y, int z);
/* the entries of the double chest with a half at (x, y, z), the half with
 * the lower x / z first; false if it is none */
bool chest_double_entries(struct server_local* s, int dim, int x, int y, int z,
						  int* first, int* second);

#endif
