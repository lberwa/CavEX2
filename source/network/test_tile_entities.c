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
	t.items[26] = (struct te_item) {276, 300, 1}; /* a worn diamond sword */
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
			  && dmg->type == TAG_SHORT && dmg->payload.tag_short == 300 && cnt
			  && cnt->type == TAG_BYTE && cnt->payload.tag_byte == 1,
		  "item fields as b1.7.3 (Slot b, id s, Damage s, Count b)");
	CHECK(items && !nbt_list_item(items, 2), "empty slots are not written");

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
	/* the chest's id becomes "MobSpawner", the Items list loses its slot */
	nbt_node* chest = nbt_list_item(list, 0);
	nbt_node* id = nbt_find_by_name(chest, "id");
	free(id->payload.tag_string);
	id->payload.tag_string = strdup("MobSpawner");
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

int main(void) {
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
