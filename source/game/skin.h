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

#ifndef GAME_SKIN_H
#define GAME_SKIN_H

/* Player skins: 64x32 RGBA images in the classic Minecraft skin layout (the
 * layout of assets/mob/char.png). Every player id has at most one skin,
 * kept as <dir>/<id>.png, plus the skin builder's choices as <dir>/<id>.json.
 * No platform code in here: used by the game, the server and tests. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SKIN_W 64
#define SKIN_H 32
#define SKIN_PNG_MAX 16384 /* bytes of an encoded skin, also on the wire */
#define SKIN_MII_LEN 74    /* Mii data sent along, all zero = no Mii */

enum skin_cat {
	SKIN_CAT_SKIN,
	SKIN_CAT_FACE,
	SKIN_CAT_EYES,
	SKIN_CAT_HAIR,
	SKIN_CAT_TOP,
	SKIN_CAT_TROUSERS,
	SKIN_CAT_SHOES,
	SKIN_CAT_BEARD,
	SKIN_CAT_GLASSES,
	SKIN_CAT_COUNT,
};

/* the skin builder's choices: template index and palette index per
 * category */
struct skin_recipe {
	uint8_t part[SKIN_CAT_COUNT];
	uint8_t color[SKIN_CAT_COUNT];
};

/* malloc'd 64x32 RGBA, or NULL for a bad PNG, a wrong size or
 * len > SKIN_PNG_MAX */
uint8_t* skin_decode(const uint8_t* png, size_t len);
/* encodes 64x32 RGBA; *png is malloc'd. false if the result would exceed
 * SKIN_PNG_MAX */
bool skin_encode(const uint8_t* rgba, uint8_t** png, size_t* len);

/* directory of the skin files, e.g. "<paths.worlds>/skins" */
void skin_set_dir(const char* dir);
/* ids may only contain A-Z a-z 0-9 _ - (they become file names) */
bool skin_load_png(const char* player_id, uint8_t png[SKIN_PNG_MAX],
				   size_t* len);
/* writes <id>.png and <id>.json, creates the directory if needed; mii is
 * the Mii the skin was made from (SKIN_MII_LEN bytes) or NULL */
bool skin_save(const char* player_id, const uint8_t* rgba,
			   const struct skin_recipe* r, const uint8_t* mii);
/* a Mii the Wii would accept (MiiKit's mii_check); all zero is none */
bool skin_mii_valid(const uint8_t* mii);
/* why skin_mii_valid refuses it ("" if it does not) */
const char* skin_mii_problem(const uint8_t* mii);
/* the Mii of the skin; false if it has none (all zero counts as none) */
bool skin_load_mii(const char* player_id, uint8_t mii[SKIN_MII_LEN]);
/* false (and r untouched) if there is no readable recipe */
bool skin_load_recipe(const char* player_id, struct skin_recipe* r);
void skin_delete(const char* player_id);

/* the finished Mii for consoles without the Mii faces (game/mii_parts.h)
 * as <id>.miip; a save without a Mii removes it. *blob is malloc'd. */
bool skin_save_parts(const char* player_id, const uint8_t* blob, size_t len);
bool skin_load_parts(const char* player_id, uint8_t** blob, size_t* len);

/* Sync with the lobby (kept in <id>.json): rev = revision of the lobby's
 * copy this skin is based on (0 = never synced), dirty = edited here since.
 * skin_save marks the skin dirty and keeps its rev. */
bool skin_sync_state(const char* player_id, uint32_t* rev, bool* dirty);
/* the lobby has this skin as revision rev: not dirty any more */
bool skin_mark_synced(const char* player_id, uint32_t rev);
/* writes a skin as it came from the lobby (png checked, stored as is) */
bool skin_store(const char* player_id, const uint8_t* png, size_t len,
				const struct skin_recipe* r, const uint8_t* mii, uint32_t rev);

#endif
