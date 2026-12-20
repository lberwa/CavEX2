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

#ifndef BLOCK_FORMAT_H
#define BLOCK_FORMAT_H

/* Block metadata as Minecraft b1.7.3 stores it. The game keeps its own
 * encoding for a few blocks (pistons, beds, doors with a hinge side,
 * chests with a facing); a chunk is converted when it is saved and loaded,
 * so CavEX worlds open in b1.7.3 and b1.7.3 worlds open in CavEX:
 * - piston 33/29 and its head 34: CavEX's enum side <-> b1.7.3's facing
 * - bed 26: the directions 1 and 3 are swapped
 * - door 64/71: b1.7.3 has no hinge bit (a door hinged on the other side
 *   is stored opened and turned back); CavEX also lists those doors
 * - chest 54: b1.7.3 stores 0 and draws it from its neighbours; a chest
 *   from Minecraft gets that facing and its double-chest pairing
 * Pure: no world, no blocks table (opacity is asked through a callback). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BF_SIDE 16
#define BF_HEIGHT 128
#define BF_BLOCKS (BF_SIDE * BF_SIDE * BF_HEIGHT) /* index y + z*128 + x*2048 */

enum block_format_source {
	BF_CAVEX_OLD,  /* written by CavEX before (its own encoding, no marker) */
	BF_B173,	   /* written by Minecraft b1.7.3 */
	BF_CAVEX_B173, /* written by CavEX in the b1.7.3 encoding (marker) */
};

/* has_marker: the chunk has Level.CavEXFormat; CavEX used to write
 * LastUpdate 0, Minecraft writes the world time */
enum block_format_source block_format_detect(bool has_marker,
											 int64_t last_update);

/* stored -> CavEX's encoding, in place (meta: BF_BLOCKS / 2 nibbles).
 * opaque(id): a full opaque block (a chest from Minecraft faces away from
 * it). left_hinges: block indexes of left-hinged door bottoms a CavEX save
 * listed (BF_CAVEX_B173 only), may be NULL. */
void block_format_load(enum block_format_source src, const uint8_t* ids,
					   uint8_t* meta, bool (*opaque)(uint8_t id),
					   const uint32_t* left_hinges, size_t hinge_count);

/* CavEX's encoding -> b1.7.3 into out (a copy of meta converted); the
 * left-hinged door bottoms are listed in *hinges (malloc'd, may be NULL) */
void block_format_save(const uint8_t* ids, const uint8_t* meta, uint8_t* out,
					   uint32_t** hinges, size_t* hinge_count);

#endif
