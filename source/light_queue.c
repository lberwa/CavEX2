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

#include <assert.h>
#include <string.h>

#include "lighting.h"

size_t lighting_updates_drop_section(struct stack* updates, w_coord_t cx,
									 w_coord_t cz) {
	assert(updates);

	size_t n = stack_size(updates);
	size_t size = updates->element_size;
	uint8_t* data = updates->data;
	size_t kept = 0;

	for(size_t i = 0; i < n; i++) {
		struct world_modification_entry e;
		memcpy(&e, data + i * size, sizeof(e));
		if(WCOORD_CHUNK_OFFSET(e.x) == cx && WCOORD_CHUNK_OFFSET(e.z) == cz)
			continue;
		if(kept != i)
			memmove(data + kept * size, data + i * size, size);
		kept++;
	}

	updates->index = kept;
	return n - kept;
}
