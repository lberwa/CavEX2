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

#include "../network/server_local.h"
#include "blocks.h"

static enum block_material getMaterial(struct block_info* this) {
	return MATERIAL_ORGANIC;
}

static size_t getBoundingBox(struct block_info* this, bool entity,
							 struct AABB* x) {
	if(x)
		aabb_setsize(x, 1.0F, 0.9375F, 1.0F);
	return 1;
}

static struct face_occlusion*
getSideMask(struct block_info* this, enum side side, struct block_info* it) {
	switch(side) {
		case SIDE_TOP: return face_occlusion_empty();
		case SIDE_BOTTOM: return face_occlusion_full();
		default: return face_occlusion_rect(15);
	}
}

static uint16_t getTextureIndex(struct block_info* this, enum side side) {
	switch(side) {
		case SIDE_TOP:
			return (this->block->metadata < 7) ?
				tex_atlas_lookup(TEXAT_FARMLAND_DRY) :
				tex_atlas_lookup(TEXAT_FARMLAND_WET);
		default: return tex_atlas_lookup(TEXAT_DIRT);
	}
}

static size_t getDroppedItem(struct block_info* this, struct item_data* it,
							 struct random_gen* g, struct server_local* s) {
	if(it) {
		it->id = BLOCK_DIRT;
		it->durability = 0;
		it->count = 1;
	}

	return 1;
}

static void onRandomTick(struct server_local* s, struct block_info* this) {
	const int y = 0;
	bool water = false;
	int8_t meta = this->block->metadata;

	for(int z = -4; z <= 4; z++) {
		for(int x = -4; x <= 4; x++) 
		{
			struct block_data w;
			if((x != 0 || y != 0 || z != 0)
			   && server_world_get_block(AWORLD(s), this->x + x,
										 this->y + y, this->z + z, &w)
			   && (w.type == BLOCK_WATER_STILL || w.type == BLOCK_WATER_FLOW)) 
			{
				water = true;
				goto go;
			}
		}
	}
	go:

	if (water) {
		meta = 7;
	} else {
		meta--;
	}
	if (meta < 1) {
		server_world_set_block(s, this->x, this->y, this->z,
			(struct block_data) { .type = BLOCK_DIRT, .metadata = 0, });
		return;
	}

	// if needs update
	if (meta != this->block->metadata) {
		// update metadata
		server_world_set_block(s, this->x, this->y, this->z,
                        (struct block_data) { .type = BLOCK_FARMLAND, .metadata = meta });
	}
}

struct block block_farmland = {
	.name = "Farmland",
	.getSideMask = getSideMask,
	.getBoundingBox = getBoundingBox,
	.getMaterial = getMaterial,
	.getTextureIndex = getTextureIndex,
	.getDroppedItem = getDroppedItem,
	.onRandomTick = onRandomTick,
	.onRightClick = NULL,
	.transparent = false,
	.renderBlock = render_block_farmland,
	.renderBlockAlways = NULL,
	.luminance = 0,
	.double_sided = false,
	.can_see_through = true,
	.opacity = 15,
	.ignore_lighting = true,
	.flammable = false,
	.place_ignore = false,
	.digging.hardness = 900,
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
