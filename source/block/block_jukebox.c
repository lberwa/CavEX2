/*
	Copyright (c) 2022 ByteBit/xtreme8000

	This file is part of CavEX2.

	CavEX2 is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX2 is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX2.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "../network/client_interface.h"
#include "../network/server_local.h"
#include "blocks.h"

/* A jukebox keeps a disc (b1.7.3's RecordPlayer.Record, metadata 1 while
 * it holds one). CavEX plays no music: a disc goes in and comes out again. */

static bool is_disc(uint16_t id) {
	return id >= ITEM_RECORD_13 && id <= ITEM_RECORD_13 + 11 && id < ITEMS_MAX
		&& items[id];
}

static void eject(struct server_local* s, int e, struct block_info* at) {
	struct item_data disc
		= {.id = s->jukebox_record[e], .durability = 0, .count = 1};
	server_local_spawn_item((vec3) {at->x + 0.5F, at->y + 1.0F, at->z + 0.5F},
							&disc, false, s);
	s->jukebox_pos[e].y = -1;
	s->jukebox_record[e] = 0;
}

static void onRightClick(struct server_local* s, struct item_data* it,
						 struct block_info* where, struct block_info* on,
						 enum side on_side) {
	(void)where;
	(void)on_side;
	if(!on) {
		place_block = true;
		return;
	}
	int e = cbpos_find(s->jukebox_pos, MAX_JUKEBOXES, ADIM(s), on->x, on->y,
					   on->z);
	if(e >= 0) {
		eject(s, e, on);
		server_world_set_block(s, on->x, on->y, on->z,
							   (struct block_data) {.type = on->block->type,
													.metadata = 0});
		return;
	}
	if(!it || !is_disc(it->id)) {
		place_block = true;
		return;
	}
	e = cbpos_free(s->jukebox_pos, MAX_JUKEBOXES);
	if(e < 0)
		return;
	s->jukebox_pos[e] = cbpos(ADIM(s), on->x, on->y, on->z);
	s->jukebox_record[e] = it->id;
	server_world_set_block(s, on->x, on->y, on->z,
						   (struct block_data) {.type = on->block->type,
												.metadata = 1});

	/* the disc leaves the hand (not in creative mode) */
	const uint8_t pid = s->active_player_id;
	if(s->players[pid]->creative)
		return;
	struct inventory* inv = &s->players[pid]->inventory;
	size_t slot = INVENTORY_SLOT_HOTBAR + inventory_get_hotbar(inv);
	struct item_data held = *it;
	if(held.count > 1)
		held.count--;
	else
		held = (struct item_data) {0};
	inventory_set_slot(inv, slot, held);
	set_inv_slot_t changes;
	set_inv_slot_init(changes);
	set_inv_slot_push(changes, slot);
	server_local_send_inv_changes(pid, changes, inv, WINDOWC_INVENTORY);
	set_inv_slot_clear(changes);
	*it = held;
}

static size_t getDroppedItem(struct block_info* this, struct item_data* it,
							 struct random_gen* g, struct server_local* s) {
	if(!it) { /* once, when the block goes: its disc falls out */
		int e = cbpos_find(s->jukebox_pos, MAX_JUKEBOXES, ADIM(s), this->x,
						   this->y, this->z);
		if(e >= 0)
			eject(s, e, this);
	}
	return block_drop_default(this, it, g, s);
}

static enum block_material getMaterial(struct block_info* this) {
	return MATERIAL_WOOD;
}

static size_t getBoundingBox(struct block_info* this, bool entity,
							 struct AABB* x) {
	if(x)
		aabb_setsize(x, 1.0F, 1.0F, 1.0F);
	return 1;
}

static struct face_occlusion*
getSideMask(struct block_info* this, enum side side, struct block_info* it) {
	return face_occlusion_full();
}

static uint16_t getTextureIndex(struct block_info* this, enum side side) {
	switch(side) {
		case SIDE_TOP: return tex_atlas_lookup(TEXAT_JUKBEBOX_TOP);
		default: return tex_atlas_lookup(TEXAT_JUKBEBOX_SIDE);
	}
}

struct block block_jukebox = {
	.name = "Jukebox",
	.getSideMask = getSideMask,
	.getBoundingBox = getBoundingBox,
	.getMaterial = getMaterial,
	.getTextureIndex = getTextureIndex,
	.getDroppedItem = getDroppedItem,
	.onRandomTick = NULL,
	.onRightClick = onRightClick,
	.transparent = false,
	.renderBlock = render_block_full,
	.renderBlockAlways = NULL,
	.luminance = 0,
	.double_sided = false,
	.can_see_through = false,
	.ignore_lighting = false,
	.flammable = false,
	.place_ignore = false,
	.digging.hardness = 3000,
	.digging.tool = TOOL_TYPE_ANY,
	.digging.min = TOOL_TIER_ANY,
	.digging.best = TOOL_TIER_ANY,
	.block_item = {
		.has_damage = false,
		.max_stack = 64,
		.renderItem = render_item_block,
		.onItemPlace = block_place_default,
		.fuel = 0,
		.render_data.block.has_default = false,
		.armor.is_armor = false,
		.tool.type = TOOL_TYPE_ANY,
	},
};
