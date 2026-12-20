/* Tests for reading the old side files (chests.dat, dispenser.dat,
 * furnaces.dat, signs.dat): they were written as raw arrays of three
 * big-endian int32 per position, which stays the format to read although
 * struct complex_block_pos now also holds the dimension. */
typedef int test_side_files_dummy_t;
#ifdef SIDE_FILES_TESTING
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "complex_block_archive.h"

static int failures, checks;

#define CHECK(cond)                                                            \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
		}                                                                      \
	} while(0)

static char dir[64];

static void put_be32(FILE* f, int32_t v) {
	uint32_t u = (uint32_t)v;
	fputc((u >> 24) & 0xFF, f);
	fputc((u >> 16) & 0xFF, f);
	fputc((u >> 8) & 0xFF, f);
	fputc(u & 0xFF, f);
}

static void put_be16(FILE* f, uint16_t v) {
	fputc(v >> 8, f);
	fputc(v & 0xFF, f);
}

static void put_item(FILE* f, uint16_t id, uint8_t durability, uint8_t count) {
	put_be16(f, id);
	fputc(durability, f);
	fputc(count, f);
}

static FILE* open_file(const char* name) {
	char path[128];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	return fopen(path, "wb");
}

/* the positions part as the old writers made it: entry 0 and 2 used */
static void put_positions(FILE* f, int n) {
	for(int i = 0; i < n; i++) {
		if(i == 0) {
			put_be32(f, -5);
			put_be32(f, 64);
			put_be32(f, 123456);
		} else if(i == 2) {
			put_be32(f, 7);
			put_be32(f, 0);
			put_be32(f, -1);
		} else {
			put_be32(f, -1);
			put_be32(f, -1);
			put_be32(f, -1);
		}
	}
}

static void check_positions(const struct complex_block_pos* p) {
	CHECK(p[0].x == -5 && p[0].y == 64 && p[0].z == 123456);
	CHECK(p[2].x == 7 && p[2].y == 0 && p[2].z == -1);
	CHECK(p[1].y < 0 && p[3].y < 0);
	CHECK(p[0].dim == 0 && p[2].dim == 0);
}

static void test_chests(void) {
	FILE* f = open_file("chests.dat");
	fputc(0, f);
	put_positions(f, MAX_CHESTS);
	for(int i = 0; i < MAX_CHESTS * MAX_CHEST_SLOTS; i++)
		put_item(f, i == 1 ? 264 : (i == MAX_CHEST_SLOTS * 2 + 53 ? 4 : 0),
				 i == 1 ? 3 : 0, i == 1 ? 5 : (i == MAX_CHEST_SLOTS * 2 + 53));
	fclose(f);

	static struct complex_block_pos pos[MAX_CHESTS];
	static struct item_data items[MAX_CHESTS][MAX_CHEST_SLOTS];
	string_t path;
	string_init_set_str(path, dir);
	chest_archive_read(pos, items[0], path);
	string_clear(path);

	check_positions(pos);
	CHECK(items[0][1].id == 264 && items[0][1].durability == 3
		  && items[0][1].count == 5);
	CHECK(items[2][53].id == 4 && items[2][53].count == 1);
	CHECK(items[0][0].id == 0);
}

static void test_dispensers(void) {
	FILE* f = open_file("dispenser.dat");
	fputc(0, f);
	put_positions(f, MAX_DISPENSERS);
	for(int i = 0; i < MAX_DISPENSERS * DISPENSER_SIZE_STORAGE; i++)
		put_item(f, i == DISPENSER_SIZE_STORAGE * 2 + 8 ? 262 : 0, 0,
				 i == DISPENSER_SIZE_STORAGE * 2 + 8 ? 16 : 0);
	fclose(f);

	static struct complex_block_pos pos[MAX_DISPENSERS];
	static struct item_data items[MAX_DISPENSERS][DISPENSER_SIZE_STORAGE];
	string_t path;
	string_init_set_str(path, dir);
	dispenser_archive_read(pos, items[0], path);
	string_clear(path);

	check_positions(pos);
	CHECK(items[2][8].id == 262 && items[2][8].count == 16);
}

static void test_signs(void) {
	FILE* f = open_file("signs.dat");
	fputc(0, f);
	put_positions(f, MAX_SIGNS);
	for(int i = 0; i < MAX_SIGNS; i++) {
		char text[SIGN_SIZE];
		memset(text, ' ', sizeof(text));
		if(i == 2)
			memcpy(text, "Hello", 5);
		fwrite(text, 1, sizeof(text), f);
	}
	fclose(f);

	static struct complex_block_pos pos[MAX_SIGNS];
	static char texts[MAX_SIGNS][SIGN_SIZE];
	string_t path;
	string_init_set_str(path, dir);
	sign_archive_read(pos, texts[0], path);
	string_clear(path);

	check_positions(pos);
	CHECK(!memcmp(texts[2], "Hello ", 6));
}

static void test_furnaces(void) {
	FILE* f = open_file("furnaces.dat");
	fputc(0, f);
	/* struct furnace_data as it was: x, y, z, 3 items, 4 uint16, packed by
	 * the compiler without padding (12 + 12 + 8 bytes) */
	for(int i = 0; i < MAX_FURNACES; i++) {
		if(i == 1) {
			put_be32(f, 100);
			put_be32(f, 30);
			put_be32(f, -100);
		} else {
			put_be32(f, -1);
			put_be32(f, -1);
			put_be32(f, -1);
		}
		put_item(f, i == 1 ? 15 : 0, 0, i == 1 ? 8 : 0);
		put_item(f, i == 1 ? 263 : 0, 0, i == 1 ? 2 : 0);
		put_item(f, 0, 0, 0);
		put_be16(f, i == 1 ? 1200 : 0); /* burn_time */
		put_be16(f, i == 1 ? 1600 : 0); /* burn_total */
		put_be16(f, i == 1 ? 50 : 0);   /* cook_time */
		put_be16(f, i == 1 ? 200 : 0);  /* cook_total */
	}
	fclose(f);

	static struct furnace_data furnaces[MAX_FURNACES];
	string_t path;
	string_init_set_str(path, dir);
	furnace_archive_read(furnaces, path);
	string_clear(path);

	CHECK(furnaces[1].pos.x == 100 && furnaces[1].pos.y == 30
		  && furnaces[1].pos.z == -100 && furnaces[1].pos.dim == 0);
	CHECK(furnaces[1].items[0].id == 15 && furnaces[1].items[0].count == 8);
	CHECK(furnaces[1].items[1].id == 263 && furnaces[1].items[1].count == 2);
	CHECK(furnaces[1].burn_time == 1200 && furnaces[1].burn_total == 1600);
	CHECK(furnaces[1].cook_time == 50 && furnaces[1].cook_total == 200);
	CHECK(furnaces[0].pos.y < 0 && furnaces[2].pos.y < 0);
}

static void test_missing_files(void) {
	static struct complex_block_pos pos[MAX_CHESTS];
	static struct item_data items[MAX_CHESTS][MAX_CHEST_SLOTS];
	string_t path;
	string_init_set_str(path, "/nonexistent-cavex-test");
	chest_archive_read(pos, items[0], path);
	string_clear(path);
	CHECK(pos[0].y < 0 && pos[MAX_CHESTS - 1].y < 0);
}

int main(void) {
	snprintf(dir, sizeof(dir), "/tmp/cavex-side-files-XXXXXX");
	if(!mkdtemp(dir)) {
		puts("cannot create a temporary folder");
		return 1;
	}
	test_chests();
	test_dispensers();
	test_signs();
	test_furnaces();
	test_missing_files();

	const char* names[] = {"chests.dat", "dispenser.dat", "signs.dat",
						   "furnaces.dat"};
	for(size_t i = 0; i < sizeof(names) / sizeof(*names); i++) {
		char p[128];
		snprintf(p, sizeof(p), "%s/%s", dir, names[i]);
		remove(p);
	}
	rmdir(dir);

	printf("test_side_files: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
