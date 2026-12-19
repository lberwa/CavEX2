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

#include <stdlib.h>
#include <string.h>

#include "../platform/thread.h"
#include "skin_table.h"

struct skin_entry {
	size_t len;
	uint8_t mii[SKIN_MII_LEN];
	size_t parts_len;
	uint8_t* parts;
	uint8_t png[];
};

static void entry_free(struct skin_entry* e) {
	if(e)
		free(e->parts);
	free(e);
}

void skin_data_free(struct skin_data* d) {
	if(d)
		free(d->parts);
	free(d);
}

static struct thread_mutex lock;
static bool lock_ready = false;
static struct skin_entry** entries; /* by slot, NULL = no skin */
static size_t entries_cap;

void skin_table_init(void) {
	if(lock_ready)
		return;
	thread_mutex_init(&lock);
	lock_ready = true;
}

void skin_table_clear(void) {
	thread_mutex_lock(&lock);
	for(size_t k = 0; k < entries_cap; k++)
		entry_free(entries[k]);
	free(entries);
	entries = NULL;
	entries_cap = 0;
	thread_mutex_unlock(&lock);
}

bool skin_table_put(uint16_t slot, const uint8_t* png, size_t len,
					const uint8_t mii[SKIN_MII_LEN], const uint8_t* parts,
					size_t parts_len) {
	if(slot >= SKIN_TABLE_MAX_SLOTS || len == 0 || len > SKIN_PNG_MAX
	   || parts_len > MII_PARTS_MAX)
		return false;
	struct skin_entry* e = malloc(sizeof(*e) + len);
	if(!e)
		return false;
	e->len = len;
	memcpy(e->mii, mii, SKIN_MII_LEN);
	memcpy(e->png, png, len);
	e->parts_len = parts && parts_len ? parts_len : 0;
	e->parts = e->parts_len ? malloc(e->parts_len) : NULL;
	if(e->parts_len && !e->parts) {
		free(e);
		return false;
	}
	if(e->parts)
		memcpy(e->parts, parts, e->parts_len);

	thread_mutex_lock(&lock);
	if(slot >= entries_cap) {
		size_t cap = slot + 1u < 16 ? 16 : slot + 1u;
		struct skin_entry** t = realloc(entries, cap * sizeof(*t));
		if(!t) {
			thread_mutex_unlock(&lock);
			entry_free(e);
			return false;
		}
		memset(t + entries_cap, 0, (cap - entries_cap) * sizeof(*t));
		entries = t;
		entries_cap = cap;
	}
	entry_free(entries[slot]);
	entries[slot] = e;
	thread_mutex_unlock(&lock);
	return true;
}

size_t skin_table_get(uint16_t slot, uint8_t* png, uint8_t mii[SKIN_MII_LEN]) {
	size_t len = 0;
	thread_mutex_lock(&lock);
	if(slot < entries_cap && entries[slot]) {
		len = entries[slot]->len;
		memcpy(png, entries[slot]->png, len);
		memcpy(mii, entries[slot]->mii, SKIN_MII_LEN);
	}
	thread_mutex_unlock(&lock);
	return len;
}

size_t skin_table_get_parts(uint16_t slot, uint8_t** parts) {
	size_t len = 0;
	*parts = NULL;
	thread_mutex_lock(&lock);
	if(slot < entries_cap && entries[slot] && entries[slot]->parts_len) {
		*parts = malloc(entries[slot]->parts_len);
		if(*parts) {
			len = entries[slot]->parts_len;
			memcpy(*parts, entries[slot]->parts, len);
		}
	}
	thread_mutex_unlock(&lock);
	return len;
}

void skin_table_remove(uint16_t slot) {
	thread_mutex_lock(&lock);
	if(slot < entries_cap) {
		entry_free(entries[slot]);
		entries[slot] = NULL;
	}
	thread_mutex_unlock(&lock);
}
