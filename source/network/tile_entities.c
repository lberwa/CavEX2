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
		t->items[s].enchant = te_enchant_read(it);
	}
}

/* the kinds with an Items list */
static bool te_has_items(enum te_kind k) {
	return k == TE_CHEST || k == TE_FURNACE || k == TE_DISPENSER;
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
		} else if(!strcmp(name, "Music")) {
			t.kind = TE_MUSIC;
			nbt_node* note = child(te, "note", TAG_BYTE);
			int n = note ? note->payload.tag_byte : 0;
			t.note = (uint8_t)(n < 0 ? 0 : (n > 24 ? 24 : n));
		} else if(!strcmp(name, "MobSpawner")) {
			t.kind = TE_MOB_SPAWNER;
			nbt_node* ent = child(te, "EntityId", TAG_STRING);
			nbt_node* delay = child(te, "Delay", TAG_SHORT);
			strncpy(t.entity_id,
					ent && ent->payload.tag_string ? ent->payload.tag_string
												   : "Pig",
					TE_ENTITY_ID - 1);
			t.delay = delay ? delay->payload.tag_short : 20;
		} else if(!strcmp(name, "RecordPlayer")) {
			t.kind = TE_RECORD_PLAYER;
			nbt_node* rec = child(te, "Record", TAG_INT);
			t.record = rec && rec->payload.tag_int > 0 ? rec->payload.tag_int
													   : 0;
		} else {
			continue; /* not one CavEX keeps */
		}
		if(te_has_items(t.kind))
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

/* CavEX's enchantment kinds (item_data.enchant >> 4) and Minecraft's ids */
static const struct {
	uint8_t kind;
	int16_t id;
} enchant_ids[] = {
	{1, 16}, /* Sharpness */
	{2, 32}, /* Efficiency */
	{3, 0},  /* Protection */
};

uint8_t te_enchant_read(nbt_node* item) {
	nbt_node* ench = child(child(item, "tag", TAG_COMPOUND), "ench", TAG_LIST);
	if(!ench)
		return 0;
	struct list_head* pos;
	list_for_each(pos, &ench->payload.tag_list->entry) {
		nbt_node* e = list_entry(pos, struct nbt_list, entry)->data;
		nbt_node* id = child(e, "id", TAG_SHORT);
		nbt_node* lvl = child(e, "lvl", TAG_SHORT);
		if(!id || !lvl || lvl->payload.tag_short <= 0)
			continue;
		int level = lvl->payload.tag_short > 15 ? 15 : lvl->payload.tag_short;
		for(size_t k = 0; k < sizeof(enchant_ids) / sizeof(*enchant_ids); k++)
			if(enchant_ids[k].id == id->payload.tag_short)
				return (uint8_t)((enchant_ids[k].kind << 4) | level);
	}
	return 0;
}

bool te_enchant_write(nbt_node* item, uint8_t enchant) {
	int level = enchant & 0x0F;
	if(!enchant || !level)
		return true;
	for(size_t k = 0; k < sizeof(enchant_ids) / sizeof(*enchant_ids); k++) {
		if(enchant_ids[k].kind != enchant >> 4)
			continue;
		nbt_node* tag = node(TAG_COMPOUND, "tag");
		nbt_node* list = list_of("ench", TAG_COMPOUND);
		nbt_node* e = node(TAG_COMPOUND, NULL);
		bool ok = tag && list && e && add_short(e, "id", enchant_ids[k].id)
			&& add_short(e, "lvl", (int16_t)level);
		ok = ok ? add(list, e) : (te_nbt_free(e), false);
		ok = ok ? add(tag, list) : (te_nbt_free(list), false);
		return ok ? add(item, tag) : (te_nbt_free(tag), false);
	}
	return true; /* a kind Minecraft does not have: not saved */
}

static const char* kind_name(enum te_kind k) {
	switch(k) {
		case TE_CHEST: return "Chest";
		case TE_FURNACE: return "Furnace";
		case TE_SIGN: return "Sign";
		case TE_MUSIC: return "Music";
		case TE_MOB_SPAWNER: return "MobSpawner";
		case TE_RECORD_PLAYER: return "RecordPlayer";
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
	if(ok && t->kind == TE_MUSIC)
		ok = add_byte(te, "note", (int8_t)t->note);
	if(ok && t->kind == TE_MOB_SPAWNER) {
		char ent[TE_ENTITY_ID];
		memcpy(ent, t->entity_id, TE_ENTITY_ID);
		ent[TE_ENTITY_ID - 1] = 0;
		ok = add_string(te, "EntityId", ent[0] ? ent : "Pig")
			&& add_short(te, "Delay", t->delay);
	}
	if(ok && t->kind == TE_RECORD_PLAYER)
		ok = add_int(te, "Record", t->record);
	if(ok && te_has_items(t->kind)) {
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
				&& add_byte(c, "Count", (int8_t)it->count)
				&& te_enchant_write(c, it->enchant);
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

/* ---- entities ---- */

bool ce_list_add(struct ce_list* l, const struct chunk_entity* e) {
	if(l->count == l->cap) {
		size_t cap = l->cap ? l->cap * 2 : 8;
		struct chunk_entity* n = realloc(l->items, cap * sizeof(*n));
		if(!n)
			return false;
		l->items = n;
		l->cap = cap;
	}
	l->items[l->count++] = *e;
	return true;
}

void ce_list_free(struct ce_list* l) {
	free(l->items);
	memset(l, 0, sizeof(*l));
}

/* the first n numbers of a list of doubles or floats */
static bool read_numbers(nbt_node* list, int n, double* out) {
	if(!list || list->type != TAG_LIST)
		return false;
	int k = 0;
	struct list_head* pos;
	list_for_each(pos, &list->payload.tag_list->entry) {
		nbt_node* v = list_entry(pos, struct nbt_list, entry)->data;
		if(k >= n || !v)
			break;
		if(v->type == TAG_DOUBLE)
			out[k++] = v->payload.tag_double;
		else if(v->type == TAG_FLOAT)
			out[k++] = v->payload.tag_float;
		else
			return false;
	}
	return k == n;
}

void ce_read(nbt_node* list, struct ce_list* out) {
	if(!list || list->type != TAG_LIST)
		return;
	struct list_head* pos;
	list_for_each(pos, &list->payload.tag_list->entry) {
		nbt_node* n = list_entry(pos, struct nbt_list, entry)->data;
		nbt_node* id = child(n, "id", TAG_STRING);
		if(!id || !id->payload.tag_string)
			continue;
		struct chunk_entity e;
		memset(&e, 0, sizeof(e));
		const char* name = id->payload.tag_string;
		if(!strcmp(name, "Item"))
			e.kind = CE_ITEM;
		else if(!strcmp(name, "Minecart"))
			e.kind = CE_MINECART;
		else if(!strcmp(name, "Boat"))
			e.kind = CE_BOAT;
		else
			continue; /* mobs and the rest are not saved by CavEX */
		double p[3], m[3] = {0, 0, 0}, r[2] = {0, 0};
		if(!read_numbers(child(n, "Pos", TAG_LIST), 3, p))
			continue;
		read_numbers(child(n, "Motion", TAG_LIST), 3, m);
		read_numbers(child(n, "Rotation", TAG_LIST), 2, r);
		for(int k = 0; k < 3; k++) {
			e.pos[k] = p[k];
			e.motion[k] = m[k];
		}
		e.yaw = (float)r[0];
		e.pitch = (float)r[1];
		nbt_node* ground = child(n, "OnGround", TAG_BYTE);
		e.on_ground = ground && ground->payload.tag_byte;
		if(e.kind == CE_MINECART) {
			/* chest and furnace minecarts are not in CavEX yet */
			nbt_node* type = child(n, "Type", TAG_INT);
			if(type && type->payload.tag_int != 0)
				continue;
		}
		if(e.kind == CE_ITEM) {
			nbt_node* stack = child(n, "Item", TAG_COMPOUND);
			nbt_node* sid = child(stack, "id", TAG_SHORT);
			nbt_node* dmg = child(stack, "Damage", TAG_SHORT);
			nbt_node* cnt = child(stack, "Count", TAG_BYTE);
			nbt_node* age = child(n, "Age", TAG_SHORT);
			if(!sid || !cnt || sid->payload.tag_short <= 0
			   || cnt->payload.tag_byte <= 0)
				continue;
			e.item.id = (uint16_t)sid->payload.tag_short;
			e.item.damage = dmg ? (uint16_t)dmg->payload.tag_short : 0;
			e.item.count = (uint8_t)cnt->payload.tag_byte;
			e.item.enchant = te_enchant_read(stack);
			e.age = age ? age->payload.tag_short : 0;
		}
		ce_list_add(out, &e);
	}
}

static bool add_number(nbt_node* list, nbt_type type, double v) {
	nbt_node* n = node(type, NULL);
	if(n && type == TAG_DOUBLE)
		n->payload.tag_double = v;
	else if(n)
		n->payload.tag_float = (float)v;
	return add(list, n);
}

static bool add_numbers(nbt_node* to, const char* name, nbt_type type,
						const double* v, int count) {
	nbt_node* l = list_of(name, type);
	bool ok = l != NULL;
	for(int k = 0; ok && k < count; k++)
		ok = add_number(l, type, v[k]);
	return ok ? add(to, l) : (te_nbt_free(l), false);
}

static bool build_entity(nbt_node* list, const struct chunk_entity* e) {
	static const char* names[] = {"Item", "Minecart", "Boat"};
	nbt_node* n = node(TAG_COMPOUND, NULL);
	double rot[2] = {e->yaw, e->pitch};
	bool ok = n && add_string(n, "id", names[e->kind])
		&& add_numbers(n, "Pos", TAG_DOUBLE, e->pos, 3)
		&& add_numbers(n, "Motion", TAG_DOUBLE, e->motion, 3)
		&& add_numbers(n, "Rotation", TAG_FLOAT, rot, 2);
	if(ok) {
		nbt_node* fall = node(TAG_FLOAT, "FallDistance");
		ok = add(n, fall) && add_short(n, "Fire", -1)
			&& add_short(n, "Air", 300)
			&& add_byte(n, "OnGround", e->on_ground ? 1 : 0);
	}
	if(ok && e->kind == CE_MINECART)
		ok = add_int(n, "Type", 0);
	if(ok && e->kind == CE_ITEM) {
		nbt_node* stack = node(TAG_COMPOUND, "Item");
		ok = stack && add_short(stack, "id", (int16_t)e->item.id)
			&& add_short(stack, "Damage", (int16_t)e->item.damage)
			&& add_byte(stack, "Count", (int8_t)e->item.count)
			&& te_enchant_write(stack, e->item.enchant);
		ok = ok ? add(n, stack) : (te_nbt_free(stack), false);
		ok = ok && add_short(n, "Health", 5) && add_short(n, "Age", e->age);
	}
	if(!ok) {
		te_nbt_free(n);
		return false;
	}
	return add(list, n);
}

nbt_node* ce_build(const struct ce_list* l) {
	nbt_node* list = list_of("Entities", TAG_COMPOUND);
	for(size_t i = 0; list && i < l->count; i++) {
		if(!build_entity(list, &l->items[i])) {
			te_nbt_free(list);
			return NULL;
		}
	}
	return list;
}
