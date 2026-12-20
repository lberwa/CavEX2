/* Tests for the dye kinds of item 351 (dye.h), as b1.7.3 has them. */
typedef int test_dye_dummy_t;
#ifdef DYE_TESTING
#include <stdio.h>
#include <string.h>

#include "dye.h"

static int failures, checks;

#define CHECK(cond)                                                            \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
		}                                                                      \
	} while(0)

static void test_names(void) {
	CHECK(!strcmp(dye_name(0), "Ink Sac"));
	CHECK(!strcmp(dye_name(1), "Rose Red"));
	CHECK(!strcmp(dye_name(3), "Cocoa Beans"));
	CHECK(!strcmp(dye_name(4), "Lapis Lazuli"));
	CHECK(!strcmp(dye_name(11), "Dandelion Yellow"));
	CHECK(!strcmp(dye_name(15), "Bone Meal"));
	/* unknown kinds fall back to the first one */
	CHECK(!strcmp(dye_name(16), "Ink Sac"));
}

static void test_tiles(void) {
	/* b1.7.3: icon (14, 4) + (d % 8) rows down + (d / 8) columns right */
	int x, y;
	dye_tile(0, &x, &y);
	CHECK(x == 14 && y == 4);
	dye_tile(4, &x, &y);
	CHECK(x == 14 && y == 8);
	dye_tile(8, &x, &y);
	CHECK(x == 15 && y == 4);
	dye_tile(15, &x, &y);
	CHECK(x == 15 && y == 11);
	dye_tile(16, &x, &y);
	CHECK(x == 14 && y == 4);
}

static void test_legacy_items(void) {
	/* CavEX's own lapis (426) and cocoa (427) become b1.7.3's dye kinds */
	uint16_t id = 426, damage = 0;
	dye_from_legacy(&id, &damage);
	CHECK(id == 351 && damage == 4);
	id = 427;
	damage = 7;
	dye_from_legacy(&id, &damage);
	CHECK(id == 351 && damage == 3);
	/* everything else stays */
	id = 351;
	damage = 11;
	dye_from_legacy(&id, &damage);
	CHECK(id == 351 && damage == 11);
	id = 276;
	damage = 1500;
	dye_from_legacy(&id, &damage);
	CHECK(id == 276 && damage == 1500);
}

int main(void) {
	test_legacy_items();
	test_names();
	test_tiles();
	printf("test_dye: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
