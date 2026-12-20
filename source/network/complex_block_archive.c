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

#include <assert.h>

#include "complex_block_archive.h"

/* The side files of old worlds (chests.dat, dispenser.dat, furnaces.dat,
 * signs.dat), only read to move their contents into the chunks: a format
 * version byte (0), then raw arrays as the old writers put them, every
 * position three big-endian int32, item ids big-endian uint16 followed by
 * the durability and count bytes. Read field by field, so the format does
 * not depend on how the structs are laid out in memory. Every position
 * read is in the Overworld (dim 0): the files did not know the world, the
 * move into the chunks looks the block up in both worlds. */

static bool read_be32(FILE* f, int32_t* v) {
	uint8_t b[4];
	if(fread(b, 1, 4, f) != 4)
		return false;
	*v = (int32_t)(((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16)
				   | ((uint32_t)b[2] << 8) | b[3]);
	return true;
}

static bool read_be16(FILE* f, uint16_t* v) {
	uint8_t b[2];
	if(fread(b, 1, 2, f) != 2)
		return false;
	*v = (uint16_t)((b[0] << 8) | b[1]);
	return true;
}

static bool read_pos(FILE* f, struct complex_block_pos* p) {
	int32_t x, y, z;
	if(!read_be32(f, &x) || !read_be32(f, &y) || !read_be32(f, &z))
		return false;
	*p = cbpos(0, x, y, z);
	return true;
}

static bool read_item(FILE* f, struct item_data* it) {
	uint8_t b[2];
	if(!read_be16(f, &it->id) || fread(b, 1, 2, f) != 2)
		return false;
	it->durability = b[0];
	it->count = b[1];
	return true;
}

/* the file in the world folder, after its version byte; NULL if none */
static FILE* open_side_file(string_t path, const char* name) {
	string_t filename;
	string_init_printf(filename, "%s/%s", string_get_cstr(path), name);
	FILE* f = fopen(string_get_cstr(filename), "rb");
	string_clear(filename);
	if(f && fgetc(f) == EOF) {
		fclose(f);
		f = NULL;
	}
	return f;
}

static void read_positions(FILE* f, struct complex_block_pos* pos, int n) {
	for(int i = 0; i < n; i++)
		if(!read_pos(f, &pos[i]))
			pos[i] = cbpos(-1, -1, -1, -1);
}

static void read_items(FILE* f, struct item_data* items, size_t n) {
	for(size_t i = 0; i < n; i++)
		if(!read_item(f, &items[i]))
			items[i] = (struct item_data) {0};
}

void chest_archive_read(struct complex_block_pos* pos, struct item_data* items,
						string_t path) {
	assert(pos && items && path);
	memset(pos, -1, MAX_CHESTS * sizeof(struct complex_block_pos));
	memset(items, 0, MAX_CHEST_SLOTS * MAX_CHESTS * sizeof(struct item_data));

	FILE* f = open_side_file(path, "chests.dat");
	if(!f)
		return;
	read_positions(f, pos, MAX_CHESTS);
	read_items(f, items, (size_t)MAX_CHEST_SLOTS * MAX_CHESTS);
	fclose(f);
}

void dispenser_archive_read(struct complex_block_pos* pos,
							struct item_data* items, string_t path) {
	assert(pos && items && path);
	memset(pos, -1, MAX_DISPENSERS * sizeof(struct complex_block_pos));
	memset(items, 0,
		   MAX_DISPENSERS * DISPENSER_SIZE_STORAGE * sizeof(struct item_data));

	FILE* f = open_side_file(path, "dispenser.dat");
	if(!f)
		return;
	read_positions(f, pos, MAX_DISPENSERS);
	read_items(f, items, (size_t)MAX_DISPENSERS * DISPENSER_SIZE_STORAGE);
	fclose(f);
}

void furnace_archive_read(struct furnace_data* furnaces, string_t path) {
	assert(furnaces && path);

	for(int i = 0; i < MAX_FURNACES; i++) {
		memset(&furnaces[i], 0, sizeof(furnaces[i]));
		furnaces[i].pos = cbpos(-1, -1, -1, -1);
	}

	FILE* f = open_side_file(path, "furnaces.dat");
	if(!f)
		return;
	/* the old struct furnace_data: position, the items, then burn_time,
	 * burn_total, cook_time, cook_total */
	for(int i = 0; i < MAX_FURNACES; i++) {
		struct furnace_data d;
		memset(&d, 0, sizeof(d));
		bool ok = read_pos(f, &d.pos);
		for(int k = 0; ok && k < FURNACE_SIZE_STORAGE; k++)
			ok = read_item(f, &d.items[k]);
		ok = ok && read_be16(f, &d.burn_time) && read_be16(f, &d.burn_total)
			&& read_be16(f, &d.cook_time) && read_be16(f, &d.cook_total);
		if(!ok)
			break;
		furnaces[i] = d;
	}
	fclose(f);
}

void sign_archive_read(struct complex_block_pos* pos, char* texts,
					   string_t path) {
	assert(pos && texts && path);
	memset(pos, -1, MAX_SIGNS * sizeof(struct complex_block_pos));
	memset(texts, ' ', MAX_SIGNS * SIGN_SIZE * sizeof(char));

	FILE* f = open_side_file(path, "signs.dat");
	if(!f)
		return;
	read_positions(f, pos, MAX_SIGNS);
	if(fread(texts, 1, MAX_SIGNS * SIGN_SIZE, f) != MAX_SIGNS * SIGN_SIZE)
		memset(texts, ' ', MAX_SIGNS * SIGN_SIZE * sizeof(char));
	fclose(f);
}
