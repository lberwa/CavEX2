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

/* A chunk saved to a region file and loaded again: the file holds b1.7.3's
 * metadata and the CavEX marker, the game gets its own back; chunks
 * without the marker are told apart by LastUpdate. Run: ./test_region_format */

#ifdef REGION_FORMAT_TESTING

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../block/blocks.h"
#include "../cNBT/nbt.h"
#include "block_format.h"
#include "region_archive.h"
#include "server_world.h"
#include "tile_entities.h"

/* no blocks table here: nothing counts as opaque */
struct block* blocks[256];

static int failures = 0, checks = 0;
#define CHECK(cond, ...)                                                       \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: ", __FILE__, __LINE__);                        \
			printf(__VA_ARGS__);                                               \
			printf("\n");                                                      \
		}                                                                      \
	} while(0)

#define IDX(x, y, z) ((size_t)(y) + (size_t)(z) * BF_HEIGHT + (size_t)(x) * BF_HEIGHT * BF_SIDE)
#define WORLD "test_region_format_tmp"

static uint8_t get(const uint8_t* m, size_t i) {
	return (m[i / 2] >> ((i % 2) * 4)) & 0xF;
}

static void set(uint8_t* m, size_t i, uint8_t v) {
	m[i / 2] = (uint8_t)((m[i / 2] & ~(0x0F << ((i % 2) * 4))) | (v << ((i % 2) * 4)));
}

static uint8_t ids[BF_BLOCKS], meta[BF_BLOCKS / 2], sky[BF_BLOCKS / 2],
	torch[BF_BLOCKS / 2], height[BF_SIDE * BF_SIDE];
static uint8_t ids2[BF_BLOCKS], meta2[BF_BLOCKS / 2], sky2[BF_BLOCKS / 2],
	torch2[BF_BLOCKS / 2], height2[BF_SIDE * BF_SIDE];

/* the Data array of chunk (0, 0) as it is in the file */
static bool raw_data(uint8_t* out, bool* marker, int64_t* update) {
	FILE* f = fopen(WORLD "/region/r.0.0.mcr", "rb");
	if(!f)
		return false;
	uint8_t head[4];
	fread(head, 1, 4, f);
	uint32_t sector = (uint32_t)(head[0] << 16 | head[1] << 8 | head[2]);
	fseek(f, (long)sector * 4096, SEEK_SET);
	uint8_t lenb[5];
	fread(lenb, 1, 5, f);
	uint32_t len = (uint32_t)(lenb[0] << 24 | lenb[1] << 16 | lenb[2] << 8 | lenb[3]) - 1;
	uint8_t* z = malloc(len);
	fread(z, 1, len, f);
	fclose(f);
	nbt_node* chunk = nbt_parse_compressed(z, len);
	free(z);
	if(!chunk)
		return false;
	nbt_node* d = nbt_find_by_path(chunk, ".Level.Data");
	nbt_node* m = nbt_find_by_path(chunk, ".Level.CavEXFormat");
	nbt_node* u = nbt_find_by_path(chunk, ".Level.LastUpdate");
	bool ok = d && d->type == TAG_BYTE_ARRAY
		&& d->payload.tag_byte_array.length == BF_BLOCKS / 2;
	if(ok)
		memcpy(out, d->payload.tag_byte_array.data, BF_BLOCKS / 2);
	*marker = m && m->type == TAG_INT && m->payload.tag_int == 1;
	*update = u && u->type == TAG_LONG ? u->payload.tag_long : -1;
	nbt_free(chunk);
	return ok;
}

int main(void) {
	mkdir(WORLD, 0755);
	string_t name;
	string_init_set_str(name, WORLD);
	struct region_archive ra;
	CHECK(region_archive_create_new(&ra, name, 0, 0, WORLD_DIM_OVERWORLD),
		  "create region");

	/* a right- and a left-hinged closed door, a bed, a piston */
	set(meta, IDX(1, 70, 1), 2); /* right, closed toward +X */
	set(meta, IDX(1, 71, 1), 2 | 8);
	ids[IDX(1, 70, 1)] = ids[IDX(1, 71, 1)] = 64;
	set(meta, IDX(3, 70, 1), 1); /* left, closed toward -Z */
	set(meta, IDX(3, 71, 1), 1 | 4 | 8);
	ids[IDX(3, 70, 1)] = ids[IDX(3, 71, 1)] = 71;
	ids[IDX(5, 64, 5)] = 26;
	set(meta, IDX(5, 64, 5), 1);
	ids[IDX(7, 64, 7)] = 33;
	set(meta, IDX(7, 64, 7), 3 | 8); /* +X, extended */

	struct server_chunk sc = {.ids = ids, .metadata = meta,
							  .lighting_sky = sky, .lighting_torch = torch,
							  .heightmap = height};
	/* a chest and a sign go into the chunk's TileEntities */
	struct te_list tes = {0};
	struct tile_entity t;
	memset(&t, 0, sizeof(t));
	t.kind = TE_CHEST;
	t.x = 9;
	t.y = 64;
	t.z = 9;
	t.slots = 27;
	t.items[5] = (struct te_item) {264, 0, 7};
	te_list_add(&tes, &t);
	memset(&t, 0, sizeof(t));
	t.kind = TE_SIGN;
	t.x = 9;
	t.y = 65;
	t.z = 9;
	strcpy(t.text[1], "CavEX");
	te_list_add(&tes, &t);
	/* an item and a boat into its Entities */
	struct ce_list ents = {0};
	struct chunk_entity ce;
	memset(&ce, 0, sizeof(ce));
	ce.kind = CE_ITEM;
	ce.pos[0] = 3.5;
	ce.pos[1] = 64.1;
	ce.pos[2] = 4.5;
	ce.item = (struct te_item) {280, 0, 2};
	ce_list_add(&ents, &ce);
	memset(&ce, 0, sizeof(ce));
	ce.kind = CE_BOAT;
	ce.pos[0] = 6.5;
	ce.pos[1] = 62.5;
	ce.pos[2] = 6.5;
	ce.yaw = 30.0F;
	ce_list_add(&ents, &ce);
	CHECK(region_archive_set_blocks(&ra, 0, 0, &sc, &tes, &ents), "save");

	uint8_t raw[BF_BLOCKS / 2];
	bool marker;
	int64_t update;
	CHECK(raw_data(raw, &marker, &update), "read the file");
	CHECK(marker, "no CavEX marker");
	CHECK(get(raw, IDX(1, 70, 1)) == 2 && get(raw, IDX(1, 71, 1)) == (2 | 8),
		  "right door in the file: %d %d", get(raw, IDX(1, 70, 1)),
		  get(raw, IDX(1, 71, 1)));
	CHECK(get(raw, IDX(3, 70, 1)) == (4 | 0) && get(raw, IDX(3, 71, 1)) == (4 | 8),
		  "left door in the file: %d %d", get(raw, IDX(3, 70, 1)),
		  get(raw, IDX(3, 71, 1)));
	CHECK(get(raw, IDX(5, 64, 5)) == 3, "bed in the file: %d",
		  get(raw, IDX(5, 64, 5)));
	CHECK(get(raw, IDX(7, 64, 7)) == (5 | 8), "piston in the file: %d",
		  get(raw, IDX(7, 64, 7)));
	CHECK(get(meta, IDX(5, 64, 5)) == 1, "saving changed the game's chunk");

	struct server_chunk back = {.ids = ids2, .metadata = meta2,
								.lighting_sky = sky2, .lighting_torch = torch2,
								.heightmap = height2};
	struct te_list tes_back = {0};
	struct ce_list ents_back = {0};
	CHECK(region_archive_get_blocks(&ra, 0, 0, &back, &tes_back, &ents_back),
		  "load: %s", region_archive_read_error());
	CHECK(ents_back.count == 2
			  && !memcmp(ents_back.items, ents.items,
						 2 * sizeof(struct chunk_entity)),
		  "entities differ after the round trip (%zu)", ents_back.count);
	ce_list_free(&ents);
	ce_list_free(&ents_back);
	CHECK(!memcmp(meta, meta2, sizeof(meta)),
		  "loaded metadata differs from what was saved");
	CHECK(tes_back.count == 2
			  && !memcmp(tes_back.items, tes.items, 2 * sizeof(struct tile_entity)),
		  "block entities differ after the round trip (%zu)", tes_back.count);
	te_list_free(&tes);
	te_list_free(&tes_back);

	region_archive_destroy(&ra);
	string_clear(name);
	remove(WORLD "/region/r.0.0.mcr");
	rmdir(WORLD "/region");
	rmdir(WORLD);
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#else
/* avoid an empty translation unit in the game build */
typedef int test_region_format_unused;
#endif /* REGION_FORMAT_TESTING */
