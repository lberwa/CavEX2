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

/* Skin textures on the client (main thread only):
 * - local players: loaded from their own skin file when a world starts, and
 *   sent to the server, which shows them to the other consoles;
 * - other players: from the skin table, when CRPC_PLAYER_SKIN arrives. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/game_state.h"
#include "../game/skin.h"
#include "../platform/mii_render.h"
#include "../platform/texture.h"
#include "client_interface.h"
#include "identity.h"
#include "server_interface.h"
#include "skin_table.h"

#define LOCAL_MAX 4

struct skin_tex {
	bool ok;
	struct tex_gfx tex;
	/* the Mii the skin was made from, all zero for none */
	bool has_mii;
	uint8_t mii[SKIN_MII_LEN];
};

static struct skin_tex local_skins[LOCAL_MAX];
/* by server slot, each malloc'd once: a loaded tex_gfx must never move
 * (the DS texture cache keeps pointers to it) */
static struct skin_tex* remote_skins[SKIN_TABLE_MAX_SLOTS];

static void skin_tex_free(struct skin_tex* t) {
	if(t->ok)
		tex_gfx_unload(&t->tex);
	t->ok = false;
	t->has_mii = false;
	memset(t->mii, 0, sizeof(t->mii));
}

/* replaces t with the skin in png (and its Mii, or NULL), or frees it for
 * a bad/missing skin */
static void skin_tex_set(struct skin_tex* t, const uint8_t* png, size_t len,
						 const uint8_t* mii) {
	skin_tex_free(t);
	uint8_t* rgba = len ? skin_decode(png, len) : NULL;
	if(!rgba)
		return;
	memset(&t->tex, 0, sizeof(t->tex));
	/* takes rgba */
	tex_gfx_load(&t->tex, rgba, SKIN_W, SKIN_H, TEX_FMT_RGBA16, false);
	t->ok = true;
	if(mii && skin_mii_valid(mii)) {
		memcpy(t->mii, mii, SKIN_MII_LEN);
		t->has_mii = true;
		mii_render_prepare(t->mii);
	} else if(mii) {
		printf("[mii] skin's Mii refused: %s\n", skin_mii_problem(mii));
	}
}

static int local_count(void) {
#ifdef SPLITSCREEN
	int n = splitscreen_player_count();
	return n > LOCAL_MAX ? LOCAL_MAX : n;
#else
	return 1;
#endif
}

void clin_skins_world_loaded(void) {
	uint8_t* png = malloc(SKIN_PNG_MAX);
	if(!png)
		return;
	for(int i = 0; i < LOCAL_MAX; i++) {
		const char* id = i < local_count() ? identity_local_profile(i) : NULL;
		size_t len = 0;
		if(!id || !skin_load_png(id, png, &len))
			len = 0;
		uint8_t mii[SKIN_MII_LEN];
		bool has_mii = id && len && skin_load_mii(id, mii);
		skin_tex_set(local_skins + i, png, len, has_mii ? mii : NULL);
		if(!local_skins[i].ok)
			continue;
		struct skin_data* d = calloc(1, sizeof(*d) + len);
		if(!d)
			continue;
		d->png_len = (uint16_t)len;
		memcpy(d->mii, local_skins[i].mii, sizeof(d->mii));
		memcpy(d->png, png, len);
		/* the finished Mii for consoles without the Mii faces */
		size_t parts_len;
		if(local_skins[i].has_mii) {
			bool have = skin_load_parts(id, &d->parts, &parts_len);
			/* a skin saved before the parts existed: a Wii makes them now */
			if(!have
			   && mii_render_export(local_skins[i].mii, &d->parts, &parts_len)) {
				skin_save_parts(id, d->parts, parts_len);
				have = true;
			}
			if(have) {
				d->parts_len = (uint32_t)parts_len;
				mii_render_set_parts(local_skins[i].mii, d->parts, parts_len);
			}
		}
		/* the server frees d */
		svin_rpc_send(&(struct server_rpc) {
			RPC_PLAYER_ID(i)
			.type = SRPC_PLAYER_SKIN,
			.payload.player_skin.skin = d,
		});
	}
	free(png);
}

void clin_skins_remote(uint16_t slot) {
	if(slot >= SKIN_TABLE_MAX_SLOTS)
		return;
	if(!remote_skins[slot]) {
		remote_skins[slot] = calloc(1, sizeof(struct skin_tex));
		if(!remote_skins[slot])
			return;
	}
	uint8_t mii[SKIN_MII_LEN];
	uint8_t* png = malloc(SKIN_PNG_MAX);
	size_t len = png ? skin_table_get(slot, png, mii) : 0;
	skin_tex_set(remote_skins[slot], png, len, mii);
	if(remote_skins[slot]->has_mii) {
		uint8_t* parts;
		size_t parts_len = skin_table_get_parts(slot, &parts);
		if(parts_len)
			mii_render_set_parts(remote_skins[slot]->mii, parts, parts_len);
		free(parts);
	}
	free(png);
}

struct tex_gfx* clin_skin_remote(uint16_t slot) {
	return slot < SKIN_TABLE_MAX_SLOTS && remote_skins[slot]
			&& remote_skins[slot]->ok
		? &remote_skins[slot]->tex
		: NULL;
}

struct tex_gfx* clin_skin_local(int index) {
	return index >= 0 && index < LOCAL_MAX && local_skins[index].ok
		? &local_skins[index].tex
		: NULL;
}

const uint8_t* clin_mii_remote(uint16_t slot) {
	return slot < SKIN_TABLE_MAX_SLOTS && remote_skins[slot]
			&& remote_skins[slot]->has_mii
		? remote_skins[slot]->mii
		: NULL;
}

const uint8_t* clin_mii_local(int index) {
	return index >= 0 && index < LOCAL_MAX && local_skins[index].has_mii
		? local_skins[index].mii
		: NULL;
}
