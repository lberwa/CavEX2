/* Tests for the loot of generated chests (chest_loot.h) */
typedef int test_chest_loot_dummy_t;
#ifdef CHEST_LOOT_TESTING
#include <stdio.h>
#include <string.h>

#include "chest_loot.h"

static int failures, checks;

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

static int stacks(const struct te_item* it) {
	int n = 0;
	for(int k = 0; k < CHEST_LOOT_SLOTS; k++)
		n += it[k].id != 0;
	return n;
}

static void test_same_chest_same_loot(void) {
	struct te_item a[CHEST_LOOT_SLOTS], b[CHEST_LOOT_SLOTS];
	chest_loot_fill(1234, 10, 40, -7, a);
	chest_loot_fill(1234, 10, 40, -7, b);
	CHECK(!memcmp(a, b, sizeof(a)), "the same chest gets the same loot");
	chest_loot_fill(1234, 11, 40, -7, b);
	CHECK(memcmp(a, b, sizeof(a)), "the chest next to it gets other loot");
	chest_loot_fill(99, 10, 40, -7, b);
	CHECK(memcmp(a, b, sizeof(a)), "another world gets other loot");
}

static void test_amounts(void) {
	int seen[CHEST_LOOT_KINDS] = {0};
	int full_sets = 0;
	for(int i = 0; i < 500; i++) {
		struct te_item it[CHEST_LOOT_SLOTS];
		chest_loot_fill(42, i * 3, 30 + i % 20, -i, it);
		int n = stacks(it);
		CHECK(n >= CHEST_LOOT_MIN_STACKS && n <= CHEST_LOOT_MAX_STACKS,
			  "%d stacks", n);
		int kinds_here = 0;
		bool kind_here[CHEST_LOOT_KINDS] = {false};
		for(int k = 0; k < CHEST_LOOT_SLOTS; k++) {
			if(!it[k].id)
				continue;
			int kind = chest_loot_kind_of(it[k].id);
			CHECK(kind >= 0, "item %u is no loot", it[k].id);
			if(kind < 0)
				continue;
			const struct chest_loot_entry* e = &chest_loot_table[kind];
			CHECK(it[k].count >= e->min && it[k].count <= e->max,
				  "%u x%u outside %u..%u", it[k].id, it[k].count, e->min,
				  e->max);
			CHECK(it[k].damage == 0 && it[k].enchant == 0, "plain item");
			seen[kind]++;
			if(!kind_here[kind])
				kinds_here++;
			kind_here[kind] = true;
		}
		full_sets += kinds_here == CHEST_LOOT_KINDS;
	}
	for(int k = 0; k < CHEST_LOOT_KINDS; k++)
		CHECK(seen[k] > 0, "item %u never found", chest_loot_table[k].id);
	/* rare things are rarer than common ones */
	CHECK(seen[chest_loot_kind_of(264)] < seen[chest_loot_kind_of(297)],
		  "diamonds (%d) rarer than bread (%d)",
		  seen[chest_loot_kind_of(264)], seen[chest_loot_kind_of(297)]);
	CHECK(full_sets == 0, "a chest never holds everything");
}

int main(void) {
	test_same_chest_same_loot();
	test_amounts();
	printf("test_chest_loot: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
