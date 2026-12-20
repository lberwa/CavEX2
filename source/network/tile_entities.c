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

#include "tile_entities.h"

bool te_list_add(struct te_list* l, const struct tile_entity* t) {
	if(l->count == l->cap) {
		size_t cap = l->cap ? l->cap * 2 : 8;
		struct tile_entity* n = realloc(l->items, cap * sizeof(*n));
		if(!n)
			return false;
		l->items = n;
		l->cap = cap;
	}
	l->items[l->count++] = *t;
	return true;
}

void te_list_free(struct te_list* l) {
	free(l->items);
	memset(l, 0, sizeof(*l));
}

/* ---- reading ---- */

static nbt_node* child(nbt_node* compound, const char* name, nbt_type type) {
	if(!compound || compound->type != TAG_COMPOUND)
		return NULL;
	struct list_head* pos;
	list_for_each(pos, &compound->payload.tag_compound->entry) {
		nbt_node* n = list_entry(pos, struct nbt_list, entry)->data;
		if(n && n->name && !strcmp(n->name, name))
			return n->type == type ? n : NULL;
	}
	return NULL;
}

static void read_items(nbt_node* te, struct tile_entity* t) {
	nbt_node* items = child(te, "Items", TAG_LIST);
	if(!items)
		return;
	struct list_head* pos;
	list_for_each(pos, &items->payload.tag_list->entry) {
		nbt_node* it = list_entry(pos, struct nbt_list, entry)->data;
		nbt_node* slot = child(it, "Slot", TAG_BYTE);
		nbt_node* id = child(it, "id", TAG_SHORT);
		nbt_node* damage = child(it, "Damage", TAG_SHORT);
		nbt_node* count = child(it, "Count", TAG_BYTE);
		if(!slot || !id || !count)
			continue;
		int s = (uint8_t)slot->payload.tag_byte;
		if(s >= TE_ITEMS_MAX || id->payload.tag_short <= 0
		   || count->payload.tag_byte <= 0)
			continue;
		/* a chest with more than 27 slots is a CavEX iron chest */
		if(t->kind == TE_CHEST && s >= 27)
			t->slots = TE_ITEMS_MAX;
		if(s >= t->slots)
			continue;
		t->items[s].id = (uint16_t)id->payload.tag_short;
		t->items[s].damage = damage ? (uint16_t)damage->payload.tag_short : 0;
		t->items[s].count = (uint8_t)count->payload.tag_byte;
	}
}

void te_read(nbt_node* list, struct te_list* out) {
	if(!list || list->type != TAG_LIST)
		return;
	struct list_head* pos;
	list_for_each(pos, &list->payload.tag_list->entry) {
		nbt_node* te = list_entry(pos, struct nbt_list, entry)->data;
		nbt_node* id = child(te, "id", TAG_STRING);
		nbt_node* x = child(te, "x", TAG_INT);
		nbt_node* y = child(te, "y", TAG_INT);
		nbt_node* z = child(te, "z", TAG_INT);
		if(!id || !x || !y || !z || !id->payload.tag_string)
			continue;
		struct tile_entity t;
		memset(&t, 0, sizeof(t));
		t.x = x->payload.tag_int;
		t.y = y->payload.tag_int;
		t.z = z->payload.tag_int;
		const char* name = id->payload.tag_string;
		if(!strcmp(name, "Chest")) {
			t.kind = TE_CHEST;
			t.slots = 27;
		} else if(!strcmp(name, "Trap")) {
			t.kind = TE_DISPENSER;
			t.slots = 9;
		} else if(!strcmp(name, "Furnace")) {
			t.kind = TE_FURNACE;
			t.slots = 3;
			nbt_node* bt = child(te, "BurnTime", TAG_SHORT);
			nbt_node* ct = child(te, "CookTime", TAG_SHORT);
			t.burn_time = bt ? bt->payload.tag_short : 0;
			t.cook_time = ct ? ct->payload.tag_short : 0;
		} else if(!strcmp(name, "Sign")) {
			t.kind = TE_SIGN;
			for(int k = 0; k < TE_SIGN_LINES; k++) {
				char key[6] = {'T', 'e', 'x', 't', (char)('1' + k), 0};
				nbt_node* line = child(te, key, TAG_STRING);
				if(line && line->payload.tag_string)
					strncpy(t.text[k], line->payload.tag_string,
							TE_SIGN_LINE - 1);
			}
		} else {
			continue; /* not one CavEX keeps */
		}
		if(t.kind != TE_SIGN)
			read_items(te, &t);
		te_list_add(out, &t);
	}
}

/* ---- building ---- */

/* a malloc'd copy (the POSIX one is hidden under -std=c99) */
static char* copy_string(const char* v) {
	size_t n = strlen(v) + 1;
	char* c = malloc(n);
	if(c)
		memcpy(c, v, n);
	return c;
}

static nbt_node* node(nbt_type type, const char* name) {
	nbt_node* n = calloc(1, sizeof(nbt_node));
	if(!n)
		return NULL;
	n->type = type;
	n->name = name ? copy_string(name) : NULL;
	if(name && !n->name) {
		free(n);
		return NULL;
	}
	if(type == TAG_COMPOUND || type == TAG_LIST) {
		struct nbt_list* head = calloc(1, sizeof(struct nbt_list));
		if(!head) {
			free(n->name);
			free(n);
			return NULL;
		}
		INIT_LIST_HEAD(&head->entry);
		if(type == TAG_COMPOUND)
			n->payload.tag_compound = head;
		else
			n->payload.tag_list = head;
	}
	return n;
}

/* adds c to a compound or list (false: out of memory, c freed) */
static bool add(nbt_node* to, nbt_node* c) {
	if(!to || !c) {
		te_nbt_free(c);
		return false;
	}
	struct nbt_list* item = calloc(1, sizeof(struct nbt_list));
	if(!item) {
		te_nbt_free(c);
		return false;
	}
	item->data = c;
	list_add_tail(&item->entry, to->type == TAG_COMPOUND
						? &to->payload.tag_compound->entry
						: &to->payload.tag_list->entry);
	return true;
}

static bool add_int(nbt_node* to, const char* name, int32_t v) {
	nbt_node* n = node(TAG_INT, name);
	if(n)
		n->payload.tag_int = v;
	return add(to, n);
}

static bool add_short(nbt_node* to, const char* name, int16_t v) {
	nbt_node* n = node(TAG_SHORT, name);
	if(n)
		n->payload.tag_short = v;
	return add(to, n);
}

static bool add_byte(nbt_node* to, const char* name, int8_t v) {
	nbt_node* n = node(TAG_BYTE, name);
	if(n)
		n->payload.tag_byte = v;
	return add(to, n);
}

static bool add_string(nbt_node* to, const char* name, const char* v) {
	nbt_node* n = node(TAG_STRING, name);
	if(n && !(n->payload.tag_string = copy_string(v))) {
		te_nbt_free(n);
		n = NULL;
	}
	return add(to, n);
}

/* a list's element type is the type of its head's data */
static nbt_node* list_of(const char* name, nbt_type type) {
	nbt_node* l = node(TAG_LIST, name);
	if(!l)
		return NULL;
	l->payload.tag_list->data = node(type, NULL);
	if(!l->payload.tag_list->data) {
		te_nbt_free(l);
		return NULL;
	}
	return l;
}

static const char* kind_name(enum te_kind k) {
	switch(k) {
		case TE_CHEST: return "Chest";
		case TE_FURNACE: return "Furnace";
		case TE_SIGN: return "Sign";
		default: return "Trap";
	}
}

static bool build_one(nbt_node* list, const struct tile_entity* t) {
	nbt_node* te = node(TAG_COMPOUND, NULL);
	bool ok = te && add_string(te, "id", kind_name(t->kind))
		&& add_int(te, "x", t->x) && add_int(te, "y", t->y)
		&& add_int(te, "z", t->z);
	if(ok && t->kind == TE_FURNACE)
		ok = add_short(te, "BurnTime", t->burn_time)
			&& add_short(te, "CookTime", t->cook_time);
	if(ok && t->kind == TE_SIGN) {
		for(int k = 0; ok && k < TE_SIGN_LINES; k++) {
			char key[6] = {'T', 'e', 'x', 't', (char)('1' + k), 0};
			char line[TE_SIGN_LINE];
			memcpy(line, t->text[k], TE_SIGN_LINE);
			line[TE_SIGN_LINE - 1] = 0;
			ok = add_string(te, key, line);
		}
	}
	if(ok && t->kind != TE_SIGN) {
		nbt_node* items = list_of("Items", TAG_COMPOUND);
		ok = items != NULL;
		for(int s = 0; ok && s < t->slots && s < TE_ITEMS_MAX; s++) {
			const struct te_item* it = &t->items[s];
			if(!it->id || !it->count)
				continue;
			nbt_node* c = node(TAG_COMPOUND, NULL);
			ok = c && add_byte(c, "Slot", (int8_t)s)
				&& add_short(c, "id", (int16_t)it->id)
				&& add_short(c, "Damage", (int16_t)it->damage)
				&& add_byte(c, "Count", (int8_t)it->count);
			ok = ok ? add(items, c) : (te_nbt_free(c), false);
		}
		ok = ok ? add(te, items) : (te_nbt_free(items), false);
	}
	if(!ok) {
		te_nbt_free(te);
		return false;
	}
	return add(list, te);
}

nbt_node* te_build(const struct te_list* l) {
	nbt_node* list = list_of("TileEntities", TAG_COMPOUND);
	for(size_t i = 0; list && i < l->count; i++) {
		if(!build_one(list, &l->items[i])) {
			te_nbt_free(list);
			return NULL;
		}
	}
	return list;
}

void te_nbt_free(nbt_node* n) {
	if(!n)
		return;
	if(n->type == TAG_COMPOUND || n->type == TAG_LIST) {
		struct nbt_list* head = n->type == TAG_COMPOUND
			? n->payload.tag_compound
			: n->payload.tag_list;
		if(head) {
			struct list_head *pos, *next;
			list_for_each_safe(pos, next, &head->entry) {
				struct nbt_list* item = list_entry(pos, struct nbt_list, entry);
				te_nbt_free(item->data);
				free(item);
			}
			if(n->type == TAG_LIST)
				te_nbt_free(head->data);
			free(head);
		}
	} else if(n->type == TAG_STRING) {
		free(n->payload.tag_string);
	}
	free(n->name);
	free(n);
}
