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

/* Block entities as b1.7.3 keeps them in a chunk (tile_entities.c): built,
 * written as NBT, parsed and read back. Run: ./test_tile_entities */

#ifdef TILE_ENTITIES_TESTING

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../cNBT/nbt.h"
#include "tile_entities.h"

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

static void sample(struct te_list* l) {
	struct tile_entity t;

	memset(&t, 0, sizeof(t));
	t.kind = TE_CHEST;
	t.x = 10;
	t.y = 64;
	t.z = -3;
	t.slots = 27;
	t.items[0] = (struct te_item) {1, 0, 64};
	/* a worn diamond sword with Sharpness III, damage above 8 bits */
	t.items[26] = (struct te_item) {276, 1500, 1, 0x13};
	te_list_add(l, &t);

	memset(&t, 0, sizeof(t));
	t.kind = TE_FURNACE;
	t.x = 11;
	t.y = 64;
	t.z = -3;
	t.slots = 3;
	t.burn_time = 120;
	t.cook_time = 77;
	t.items[0] = (struct te_item) {15, 0, 3};
	t.items[1] = (struct te_item) {263, 0, 5};
	te_list_add(l, &t);

	memset(&t, 0, sizeof(t));
	t.kind = TE_SIGN;
	t.x = 12;
	t.y = 65;
	t.z = -3;
	strcpy(t.text[0], "Hello");
	strcpy(t.text[3], "fifteen chars!!");
	te_list_add(l, &t);

	memset(&t, 0, sizeof(t));
	t.kind = TE_DISPENSER;
	t.x = 13;
	t.y = 64;
	t.z = -3;
	t.slots = 9;
	t.items[8] = (struct te_item) {262, 0, 16};
	te_list_add(l, &t);
}

static nbt_node* wrap(nbt_node* list) {
	/* the chunk's Level compound with the list in it */
	nbt_node* level = calloc(1, sizeof(nbt_node));
	level->type = TAG_COMPOUND;
	level->name = strdup("Level");
	level->payload.tag_compound = calloc(1, sizeof(struct nbt_list));
	INIT_LIST_HEAD(&level->payload.tag_compound->entry);
	struct nbt_list* item = calloc(1, sizeof(struct nbt_list));
	item->data = list;
	list_add_tail(&item->entry, &level->payload.tag_compound->entry);
	nbt_node* root = calloc(1, sizeof(nbt_node));
	root->type = TAG_COMPOUND;
	root->name = strdup("");
	root->payload.tag_compound = calloc(1, sizeof(struct nbt_list));
	INIT_LIST_HEAD(&root->payload.tag_compound->entry);
	struct nbt_list* r = calloc(1, sizeof(struct nbt_list));
	r->data = level;
	list_add_tail(&r->entry, &root->payload.tag_compound->entry);
	return root;
}

static void test_names_as_b173(void) {
	struct te_list l = {0};
	sample(&l);
	nbt_node* list = te_build(&l);
	CHECK(list && list->type == TAG_LIST && !strcmp(list->name, "TileEntities"),
		  "list");
	nbt_node* chest = nbt_list_item(list, 0);
	nbt_node* id = chest ? nbt_find_by_name(chest, "id") : NULL;
	CHECK(id && id->type == TAG_STRING && !strcmp(id->payload.tag_string, "Chest"),
		  "chest id");
	nbt_node* x = chest ? nbt_find_by_name(chest, "x") : NULL;
	CHECK(x && x->type == TAG_INT && x->payload.tag_int == 10, "chest x");
	nbt_node* items = chest ? nbt_find_by_name(chest, "Items") : NULL;
	CHECK(items && items->type == TAG_LIST, "Items list");
	nbt_node* it = items ? nbt_list_item(items, 1) : NULL;
	nbt_node* slot = it ? nbt_find_by_name(it, "Slot") : NULL;
	nbt_node* iid = it ? nbt_find_by_name(it, "id") : NULL;
	nbt_node* dmg = it ? nbt_find_by_name(it, "Damage") : NULL;
	nbt_node* cnt = it ? nbt_find_by_name(it, "Count") : NULL;
	CHECK(slot && slot->type == TAG_BYTE && slot->payload.tag_byte == 26 && iid
			  && iid->type == TAG_SHORT && iid->payload.tag_short == 276 && dmg
			  && dmg->type == TAG_SHORT && dmg->payload.tag_short == 1500 && cnt
			  && cnt->type == TAG_BYTE && cnt->payload.tag_byte == 1,
		  "item fields as b1.7.3 (Slot b, id s, Damage s, Count b)");
	CHECK(items && !nbt_list_item(items, 2), "empty slots are not written");
	nbt_node* ench = it ? nbt_find_by_path(it, ".tag.ench") : NULL;
	nbt_node* e0 = ench ? nbt_list_item(ench, 0) : NULL;
	nbt_node* eid = e0 ? nbt_find_by_name(e0, "id") : NULL;
	nbt_node* elvl = e0 ? nbt_find_by_name(e0, "lvl") : NULL;
	CHECK(eid && eid->payload.tag_short == 16 && elvl
			  && elvl->payload.tag_short == 3,
		  "Sharpness III as tag.ench [{id 16, lvl 3}]");

	nbt_node* furnace = nbt_list_item(list, 1);
	nbt_node* bt = furnace ? nbt_find_by_name(furnace, "BurnTime") : NULL;
	nbt_node* ct = furnace ? nbt_find_by_name(furnace, "CookTime") : NULL;
	CHECK(bt && bt->type == TAG_SHORT && bt->payload.tag_short == 120 && ct
			  && ct->type == TAG_SHORT && ct->payload.tag_short == 77,
		  "furnace times");
	nbt_node* sign = nbt_list_item(list, 2);
	nbt_node* t1 = sign ? nbt_find_by_name(sign, "Text1") : NULL;
	nbt_node* t2 = sign ? nbt_find_by_name(sign, "Text2") : NULL;
	CHECK(t1 && t1->type == TAG_STRING && !strcmp(t1->payload.tag_string, "Hello")
			  && t2 && !strcmp(t2->payload.tag_string, ""),
		  "sign text");
	nbt_node* trap = nbt_list_item(list, 3);
	nbt_node* tid = trap ? nbt_find_by_name(trap, "id") : NULL;
	CHECK(tid && !strcmp(tid->payload.tag_string, "Trap"), "dispenser is Trap");
	te_nbt_free(list);
	te_list_free(&l);
}

static void test_roundtrip(void) {
	struct te_list l = {0};
	sample(&l);
	nbt_node* root = wrap(te_build(&l));
	struct buffer b = nbt_dump_binary(root);
	te_nbt_free(root);
	CHECK(b.data != NULL, "dump");
	nbt_node* parsed = nbt_parse(b.data, b.len);
	free(b.data);
	CHECK(parsed != NULL, "parse");
	struct te_list back = {0};
	te_read(nbt_find_by_path(parsed, ".Level.TileEntities"), &back);
	nbt_free(parsed);
	CHECK(back.count == 4, "%zu block entities", back.count);
	for(size_t i = 0; i < back.count && i < l.count; i++)
		CHECK(!memcmp(&back.items[i], &l.items[i], sizeof(struct tile_entity)),
			  "entity %zu differs", i);
	te_list_free(&back);
	te_list_free(&l);
}

/* what b1.7.3 might hold that CavEX does not take: skipped, no crash */
static void test_skips(void) {
	struct te_list l = {0};
	struct tile_entity t;
	memset(&t, 0, sizeof(t));
	t.kind = TE_CHEST;
	t.slots = 27;
	te_list_add(&l, &t);
	nbt_node* list = te_build(&l);
	/* the chest's id becomes "Piston" (a moving piston, not kept) */
	nbt_node* chest = nbt_list_item(list, 0);
	nbt_node* id = nbt_find_by_name(chest, "id");
	free(id->payload.tag_string);
	id->payload.tag_string = strdup("Piston");
	struct te_list back = {0};
	te_read(list, &back);
	CHECK(back.count == 0, "an unknown block entity was taken");
	te_read(NULL, &back);
	CHECK(back.count == 0, "NULL list");
	te_nbt_free(list);
	te_list_free(&l);
}

/* chest slots beyond what the kind holds are dropped */
static void test_slot_range(void) {
	struct te_list l = {0};
	struct tile_entity t;
	memset(&t, 0, sizeof(t));
	t.kind = TE_DISPENSER;
	t.slots = 9;
	t.items[3] = (struct te_item) {4, 0, 1};
	te_list_add(&l, &t);
	nbt_node* list = te_build(&l);
	nbt_node* items = nbt_find_by_name(nbt_list_item(list, 0), "Items");
	nbt_node* slot = nbt_find_by_name(nbt_list_item(items, 0), "Slot");
	slot->payload.tag_byte = 40; /* a dispenser has 9 */
	struct te_list back = {0};
	te_read(list, &back);
	CHECK(back.count == 1 && back.items[0].items[3].id == 0,
		  "slot 40 of a dispenser was not dropped");
	te_list_free(&back);
	te_nbt_free(list);
	te_list_free(&l);
}

/* ---- entities: items, minecarts, boats ---- */

static void sample_entities(struct ce_list* l) {
	struct chunk_entity e;
	memset(&e, 0, sizeof(e));
	e.kind = CE_ITEM;
	e.pos[0] = 10.5;
	e.pos[1] = 64.25;
	e.pos[2] = -3.75;
	e.motion[1] = -0.08;
	e.age = 1234;
	e.on_ground = true;
	e.item = (struct te_item) {264, 0, 3};
	ce_list_add(l, &e);

	memset(&e, 0, sizeof(e));
	e.kind = CE_MINECART;
	e.pos[0] = 11.5;
	e.pos[1] = 65;
	e.pos[2] = -2.5;
	e.yaw = 90.0F;
	ce_list_add(l, &e);

	memset(&e, 0, sizeof(e));
	e.kind = CE_BOAT;
	e.pos[0] = 12.5;
	e.pos[1] = 62.5;
	e.pos[2] = -1.5;
	e.yaw = -45.0F;
	ce_list_add(l, &e);
}

static void test_entity_names_as_b173(void) {
	struct ce_list l = {0};
	sample_entities(&l);
	nbt_node* list = ce_build(&l);
	CHECK(list && list->type == TAG_LIST && !strcmp(list->name, "Entities"),
		  "Entities list");
	nbt_node* item = nbt_list_item(list, 0);
	nbt_node* id = item ? nbt_find_by_name(item, "id") : NULL;
	CHECK(id && !strcmp(id->payload.tag_string, "Item"), "Item id");
	nbt_node* pos = item ? nbt_find_by_name(item, "Pos") : NULL;
	nbt_node* px = pos ? nbt_list_item(pos, 0) : NULL;
	CHECK(px && px->type == TAG_DOUBLE && px->payload.tag_double == 10.5,
		  "Pos is a list of doubles");
	nbt_node* mot = item ? nbt_find_by_name(item, "Motion") : NULL;
	nbt_node* rot = item ? nbt_find_by_name(item, "Rotation") : NULL;
	nbt_node* r0 = rot ? nbt_list_item(rot, 0) : NULL;
	CHECK(mot && mot->type == TAG_LIST && r0 && r0->type == TAG_FLOAT,
		  "Motion doubles, Rotation floats");
	nbt_node* age = item ? nbt_find_by_name(item, "Age") : NULL;
	nbt_node* hp = item ? nbt_find_by_name(item, "Health") : NULL;
	CHECK(age && age->type == TAG_SHORT && age->payload.tag_short == 1234 && hp
			  && hp->type == TAG_SHORT,
		  "item Age and Health");
	nbt_node* stack = item ? nbt_find_by_name(item, "Item") : NULL;
	nbt_node* sid = stack ? nbt_find_by_name(stack, "id") : NULL;
	nbt_node* scount = stack ? nbt_find_by_name(stack, "Count") : NULL;
	CHECK(stack && stack->type == TAG_COMPOUND && sid
			  && sid->payload.tag_short == 264 && scount
			  && scount->payload.tag_byte == 3,
		  "item stack");
	nbt_node* cart = nbt_list_item(list, 1);
	nbt_node* cid = cart ? nbt_find_by_name(cart, "id") : NULL;
	nbt_node* type = cart ? nbt_find_by_name(cart, "Type") : NULL;
	CHECK(cid && !strcmp(cid->payload.tag_string, "Minecart") && type
			  && type->type == TAG_INT && type->payload.tag_int == 0,
		  "Minecart, Type 0");
	nbt_node* boat = nbt_list_item(list, 2);
	nbt_node* bid = boat ? nbt_find_by_name(boat, "id") : NULL;
	CHECK(bid && !strcmp(bid->payload.tag_string, "Boat"), "Boat");
	te_nbt_free(list);
	ce_list_free(&l);
}

static void test_entity_roundtrip(void) {
	struct ce_list l = {0};
	sample_entities(&l);
	nbt_node* root = wrap(ce_build(&l));
	struct buffer b = nbt_dump_binary(root);
	te_nbt_free(root);
	nbt_node* parsed = nbt_parse(b.data, b.len);
	free(b.data);
	struct ce_list back = {0};
	ce_read(nbt_find_by_path(parsed, ".Level.Entities"), &back);
	nbt_free(parsed);
	CHECK(back.count == 3, "%zu entities", back.count);
	for(size_t i = 0; i < back.count && i < l.count; i++)
		CHECK(!memcmp(&back.items[i], &l.items[i], sizeof(struct chunk_entity)),
			  "entity %zu differs", i);
	ce_list_free(&back);
	ce_list_free(&l);
}

/* mobs, arrows and the like are not taken */
static void test_entity_skips(void) {
	struct ce_list l = {0};
	sample_entities(&l);
	nbt_node* list = ce_build(&l);
	nbt_node* boat = nbt_list_item(list, 2);
	nbt_node* id = nbt_find_by_name(boat, "id");
	free(id->payload.tag_string);
	id->payload.tag_string = malloc(4);
	strcpy(id->payload.tag_string, "Pig");
	struct ce_list back = {0};
	ce_read(list, &back);
	CHECK(back.count == 2, "a Pig was taken (%zu)", back.count);
	/* an item without a stack is no item */
	nbt_node* item = nbt_list_item(list, 0);
	nbt_node* stack = nbt_find_by_name(item, "Item");
	free(stack->name);
	stack->name = malloc(5);
	strcpy(stack->name, "Xtem");
	ce_list_free(&back);
	ce_read(list, &back);
	CHECK(back.count == 1, "an item without a stack was taken (%zu)",
		  back.count);
	ce_list_free(&back);
	te_nbt_free(list);
	ce_list_free(&l);
}

/* the enchantment as Minecraft 1.0 keeps it: tag {ench: [{id, lvl}]} */
static void test_enchant_as_minecraft(void) {
	static const struct {
		uint8_t enchant;
		int16_t id, lvl;
	} cases[] = {
		{0x13, 16, 3}, /* Sharpness III */
		{0x22, 32, 2}, /* Efficiency II */
		{0x31, 0, 1},  /* Protection I */
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
		nbt_node* stack = calloc(1, sizeof(nbt_node));
		stack->type = TAG_COMPOUND;
		stack->payload.tag_compound = calloc(1, sizeof(struct nbt_list));
		INIT_LIST_HEAD(&stack->payload.tag_compound->entry);
		CHECK(te_enchant_write(stack, cases[i].enchant), "write %zu", i);
		nbt_node* ench = nbt_find_by_path(stack, ".tag.ench");
		CHECK(ench && ench->type == TAG_LIST
				  && list_length(&ench->payload.tag_list->entry) == 1,
			  "tag.ench of %zu", i);
		if(ench && ench->type == TAG_LIST
		   && !list_empty(&ench->payload.tag_list->entry)) {
			nbt_node* e = list_entry(ench->payload.tag_list->entry.flink,
									 struct nbt_list, entry)->data;
			nbt_node* id = nbt_find_by_name(e, "id");
			nbt_node* lvl = nbt_find_by_name(e, "lvl");
			CHECK(id && id->type == TAG_SHORT
					  && id->payload.tag_short == cases[i].id,
				  "id of %zu", i);
			CHECK(lvl && lvl->type == TAG_SHORT
					  && lvl->payload.tag_short == cases[i].lvl,
				  "lvl of %zu", i);
		}
		CHECK(te_enchant_read(stack) == cases[i].enchant, "read back %zu", i);
		te_nbt_free(stack);
	}

	/* nothing to write for no enchantment; unknown ones read as none */
	nbt_node* stack = calloc(1, sizeof(nbt_node));
	stack->type = TAG_COMPOUND;
	stack->payload.tag_compound = calloc(1, sizeof(struct nbt_list));
	INIT_LIST_HEAD(&stack->payload.tag_compound->entry);
	CHECK(te_enchant_write(stack, 0), "write none");
	CHECK(!nbt_find_by_path(stack, ".tag"), "no tag for no enchantment");
	CHECK(te_enchant_read(stack) == 0, "read none");
	te_nbt_free(stack);
}

/* note block, mob spawner and jukebox as b1.7.3 keeps them */
static void test_music_spawner_record(void) {
	struct te_list l = {0};
	struct tile_entity t;

	memset(&t, 0, sizeof(t));
	t.kind = TE_MUSIC;
	t.x = 1;
	t.y = 2;
	t.z = 3;
	t.note = 24;
	te_list_add(&l, &t);

	memset(&t, 0, sizeof(t));
	t.kind = TE_MOB_SPAWNER;
	t.x = -40;
	t.y = 20;
	t.z = 7;
	strcpy(t.entity_id, "Skeleton");
	t.delay = 120;
	te_list_add(&l, &t);

	memset(&t, 0, sizeof(t));
	t.kind = TE_RECORD_PLAYER;
	t.x = 5;
	t.y = 64;
	t.z = 5;
	t.record = 2256;
	te_list_add(&l, &t);

	nbt_node* list = te_build(&l);
	nbt_node* music = list ? nbt_list_item(list, 0) : NULL;
	nbt_node* id = music ? nbt_find_by_name(music, "id") : NULL;
	nbt_node* note = music ? nbt_find_by_name(music, "note") : NULL;
	CHECK(id && !strcmp(id->payload.tag_string, "Music") && note
			  && note->type == TAG_BYTE && note->payload.tag_byte == 24,
		  "Music {note b}");
	CHECK(music && !nbt_find_by_name(music, "Items"), "Music without Items");

	nbt_node* sp = list ? nbt_list_item(list, 1) : NULL;
	nbt_node* sid = sp ? nbt_find_by_name(sp, "id") : NULL;
	nbt_node* ent = sp ? nbt_find_by_name(sp, "EntityId") : NULL;
	nbt_node* delay = sp ? nbt_find_by_name(sp, "Delay") : NULL;
	CHECK(sid && !strcmp(sid->payload.tag_string, "MobSpawner") && ent
			  && ent->type == TAG_STRING
			  && !strcmp(ent->payload.tag_string, "Skeleton") && delay
			  && delay->type == TAG_SHORT && delay->payload.tag_short == 120,
		  "MobSpawner {EntityId, Delay s}");

	nbt_node* rp = list ? nbt_list_item(list, 2) : NULL;
	nbt_node* rid = rp ? nbt_find_by_name(rp, "id") : NULL;
	nbt_node* rec = rp ? nbt_find_by_name(rp, "Record") : NULL;
	CHECK(rid && !strcmp(rid->payload.tag_string, "RecordPlayer") && rec
			  && rec->type == TAG_INT && rec->payload.tag_int == 2256,
		  "RecordPlayer {Record i}");

	nbt_node* root = wrap(list);
	struct buffer b = nbt_dump_binary(root);
	te_nbt_free(root);
	nbt_node* parsed = nbt_parse(b.data, b.len);
	free(b.data);
	struct te_list back = {0};
	te_read(nbt_find_by_path(parsed, ".Level.TileEntities"), &back);
	nbt_free(parsed);
	CHECK(back.count == 3, "%zu read back", back.count);
	for(size_t i = 0; i < back.count && i < l.count; i++)
		CHECK(!memcmp(&back.items[i], &l.items[i], sizeof(struct tile_entity)),
			  "block entity %zu differs", i);
	te_list_free(&back);
	te_list_free(&l);
}

int main(void) {
	test_music_spawner_record();
	test_enchant_as_minecraft();
	test_entity_names_as_b173();
	test_entity_roundtrip();
	test_entity_skips();
	test_names_as_b173();
	test_roundtrip();
	test_skips();
	test_slot_range();
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#else
/* avoid an empty translation unit in the game build */
typedef int test_tile_entities_unused;
#endif /* TILE_ENTITIES_TESTING */
