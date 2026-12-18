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

#include "../../block/blocks.h"
#include "../../network/server_local.h"
#include "../../network/server_world.h"

static bool onItemPlace(struct server_local* s, struct item_data* it,
						struct block_info* where, struct block_info* on,
						enum side on_side) {
	(void)it;
	(void)where;

	if(!on || !on->block)
		return false;
	if(on->block->type != BLOCK_FARMLAND || on_side != SIDE_TOP)
		return false;

	const int tx = on->x;
	const int ty = on->y + 1;
	const int tz = on->z;
	struct block_data blk;

	if(!server_world_get_block(AWORLD(s), tx, ty, tz, &blk))
		return false;
	if(blk.type != BLOCK_AIR)
		return false;

	server_world_set_block(s, tx, ty, tz, (struct block_data) {
		.type = BLOCK_MELON_STEM,
		.metadata = 0,
		.sky_light = 0,
		.torch_light = 0,
	});
	return true;
}

struct item item_melon_seeds = {
	.name = "Melon Seeds",
	.has_damage = false,
	.max_stack = 64,
	.fuel = 0,
	.renderItem = render_item_flat,
	.onItemPlace = onItemPlace,
	.armor.is_armor = false,
	.tool.type = TOOL_TYPE_ANY,
	.render_data = {
		.item = {
			.texture_x = 10,
			.texture_y = 6,
		},
	},
};
