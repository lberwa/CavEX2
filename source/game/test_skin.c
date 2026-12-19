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

/* Tests of player skins: PNG validation, skin files, recipes. */

/* built only as the test_skin program (the Wii build takes every .c file
 * of this directory) */
#ifdef SKIN_TESTING

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../lodepng/lodepng.h"
#include "skin.h"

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

#define TEST_DIR "test_skin_tmp/skins"

static uint8_t pattern[SKIN_W * SKIN_H * 4];

static void make_pattern(void) {
	for(int k = 0; k < SKIN_W * SKIN_H; k++) {
		pattern[k * 4 + 0] = (uint8_t)(k * 7);
		pattern[k * 4 + 1] = (uint8_t)(k * 13);
		pattern[k * 4 + 2] = (uint8_t)(k / 8);
		pattern[k * 4 + 3] = (k % 5) ? 255 : 0;
	}
	/* fully transparent pixels: only alpha matters */
	for(int k = 0; k < SKIN_W * SKIN_H; k++)
		if(!pattern[k * 4 + 3])
			pattern[k * 4 + 0] = pattern[k * 4 + 1] = pattern[k * 4 + 2] = 0;
}

static void test_decode_roundtrip(void) {
	uint8_t* png;
	size_t len;
	CHECK(skin_encode(pattern, &png, &len), "encode failed");
	CHECK(len > 0 && len <= SKIN_PNG_MAX, "len %zu", len);
	uint8_t* rgba = skin_decode(png, len);
	CHECK(rgba != NULL, "decode failed");
	if(rgba)
		CHECK(!memcmp(rgba, pattern, sizeof(pattern)), "pixels differ");
	free(rgba);
	free(png);
}

static void test_decode_rejects(void) {
	uint8_t small[32 * 32 * 4];
	memset(small, 200, sizeof(small));
	unsigned char* png;
	size_t len;
	lodepng_encode32(&png, &len, small, 32, 32);
	CHECK(skin_decode(png, len) == NULL, "32x32 accepted");
	free(png);

	uint8_t junk[500];
	for(size_t k = 0; k < sizeof(junk); k++)
		junk[k] = (uint8_t)(k * 31);
	CHECK(skin_decode(junk, sizeof(junk)) == NULL, "junk accepted");

	/* a valid PNG, but claimed to be larger than allowed */
	uint8_t* ok;
	skin_encode(pattern, &ok, &len);
	uint8_t* big = calloc(1, SKIN_PNG_MAX + 1);
	memcpy(big, ok, len);
	CHECK(skin_decode(big, SKIN_PNG_MAX + 1) == NULL, "oversize accepted");
	free(big);
	free(ok);
	CHECK(skin_decode(NULL, 0) == NULL, "NULL accepted");
}

static struct skin_recipe sample_recipe(void) {
	struct skin_recipe r;
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		r.part[c] = (uint8_t)(c + 1);
		r.color[c] = (uint8_t)(c * 2);
	}
	return r;
}

static void test_save_load(void) {
	struct skin_recipe r = sample_recipe();
	CHECK(skin_save("abc", pattern, &r), "save failed");
	uint8_t png[SKIN_PNG_MAX];
	size_t len = 0;
	CHECK(skin_load_png("abc", png, &len), "load png failed");
	uint8_t* rgba = skin_decode(png, len);
	CHECK(rgba && !memcmp(rgba, pattern, sizeof(pattern)), "saved pixels");
	free(rgba);
	struct skin_recipe back;
	memset(&back, 0xEE, sizeof(back));
	CHECK(skin_load_recipe("abc", &back), "load recipe failed");
	CHECK(!memcmp(&back, &r, sizeof(r)), "recipe differs");
}

static void test_bad_json(void) {
	struct skin_recipe r = sample_recipe();
	skin_save("abc", pattern, &r);
	FILE* f = fopen(TEST_DIR "/abc.json", "w");
	fputs("garbage", f);
	fclose(f);
	struct skin_recipe back;
	memset(&back, 0x11, sizeof(back));
	CHECK(!skin_load_recipe("abc", &back), "garbage json accepted");
	CHECK(back.part[0] == 0x11, "recipe touched on failure");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(skin_load_png("abc", png, &len), "png lost with bad json");
}

static void test_delete(void) {
	struct skin_recipe r = sample_recipe();
	skin_save("abc", pattern, &r);
	skin_delete("abc");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(!skin_load_png("abc", png, &len), "png still there");
	CHECK(!skin_load_recipe("abc", &r), "json still there");
}

static void test_path_safety(void) {
	struct skin_recipe r = sample_recipe();
	CHECK(!skin_save("../x", pattern, &r), "../x accepted");
	CHECK(!skin_save("", pattern, &r), "empty id accepted");
	CHECK(!skin_save("a/b", pattern, &r), "a/b accepted");
	uint8_t png[SKIN_PNG_MAX];
	size_t len;
	CHECK(!skin_load_png("../x", png, &len), "load ../x accepted");
}

int main(void) {
	mkdir("test_skin_tmp", 0755);
	skin_set_dir(TEST_DIR); /* does not exist yet: skin_save creates it */
	make_pattern();

	test_decode_roundtrip();
	test_decode_rejects();
	test_save_load();
	test_bad_json();
	test_delete();
	test_path_safety();

	remove(TEST_DIR "/abc.png");
	remove(TEST_DIR "/abc.json");
	rmdir(TEST_DIR);
	rmdir("test_skin_tmp");
	printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}

#endif /* SKIN_TESTING */
