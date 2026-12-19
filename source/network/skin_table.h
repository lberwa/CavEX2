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

#ifndef SKIN_TABLE_H
#define SKIN_TABLE_H

/* The skins of the players of a game, by server player slot (PNG bytes +
 * Mii data). One table per process, safe to use from every thread:
 * - on the host, the server stores the skins its players sent; the host's
 *   own client and the network writer (CRPC_PLAYER_SKIN) read them;
 * - on a remote client, the network reader stores the skins the host sent.
 * Messages only carry the slot, so a skin is never copied per receiver. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../game/mii_parts.h"
#include "../game/skin.h"

#define SKIN_TABLE_MAX_SLOTS 1024

/* SRPC_PLAYER_SKIN payload, malloc'd with png_len bytes after it, parts
 * malloc'd of its own (the finished Mii, game/mii_parts.h, or NULL); the
 * receiver of the RPC frees it with skin_data_free */
struct skin_data {
	uint16_t png_len;
	uint8_t mii[SKIN_MII_LEN];
	uint32_t parts_len;
	uint8_t* parts;
	uint8_t png[];
};

void skin_data_free(struct skin_data* d);

void skin_table_init(void);
void skin_table_clear(void);
/* copies; false for slot >= SKIN_TABLE_MAX_SLOTS, len 0 or > SKIN_PNG_MAX,
 * parts_len > MII_PARTS_MAX (parts NULL or parts_len 0: none) */
bool skin_table_put(uint16_t slot, const uint8_t* png, size_t len,
					const uint8_t mii[SKIN_MII_LEN], const uint8_t* parts,
					size_t parts_len);
/* copies the skin out (png: SKIN_PNG_MAX bytes); returns its length,
 * 0 = no skin */
size_t skin_table_get(uint16_t slot, uint8_t* png, uint8_t mii[SKIN_MII_LEN]);
/* the slot's parts as a malloc'd copy in *parts; 0 = none */
size_t skin_table_get_parts(uint16_t slot, uint8_t** parts);
void skin_table_remove(uint16_t slot);

#endif
