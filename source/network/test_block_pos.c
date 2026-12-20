/* Tests for the block entity position tables (block_pos.h): the same
 * coordinates in the Overworld and in the Nether are different entries. */
typedef int test_block_pos_dummy_t;
#ifdef BLOCK_POS_TESTING
#include <stdio.h>
#include <string.h>

#include "block_pos.h"

static int failures, checks;

#define CHECK(cond)                                                            \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
		}                                                                      \
	} while(0)

#define N 4

static void empty(struct complex_block_pos* t) {
	memset(t, -1, N * sizeof(*t));
}

static void test_same_place_other_dimension(void) {
	struct complex_block_pos t[N];
	empty(t);

	int a = cbpos_free_or_at(t, N, 0, 10, 64, -3);
	CHECK(a == 0);
	t[a] = cbpos(0, 10, 64, -3);

	/* the Nether block at the same coordinates gets its own entry */
	int b = cbpos_free_or_at(t, N, 1, 10, 64, -3);
	CHECK(b == 1);
	t[b] = cbpos(1, 10, 64, -3);

	CHECK(cbpos_find(t, N, 0, 10, 64, -3) == 0);
	CHECK(cbpos_find(t, N, 1, 10, 64, -3) == 1);
	CHECK(cbpos_free_or_at(t, N, 1, 10, 64, -3) == 1);
	CHECK(cbpos_find(t, N, 0, 10, 65, -3) == -1);
}

static void test_empty_entries_never_match(void) {
	struct complex_block_pos t[N];
	empty(t);
	CHECK(cbpos_find(t, N, 0, -1, -1, -1) == -1);
	CHECK(cbpos_find(t, N, -1, -1, -1, -1) == -1);
	CHECK(cbpos_free(t, N) == 0);
}

static void test_full_table(void) {
	struct complex_block_pos t[N];
	for(int i = 0; i < N; i++)
		t[i] = cbpos(0, i, 5, 0);
	CHECK(cbpos_free(t, N) == -1);
	CHECK(cbpos_free_or_at(t, N, 0, 2, 5, 0) == 2);
	CHECK(cbpos_free_or_at(t, N, 1, 2, 5, 0) == -1);
}

static void test_is(void) {
	struct complex_block_pos p = cbpos(1, -40, 0, 7);
	CHECK(cbpos_is(&p, 1, -40, 0, 7));
	CHECK(!cbpos_is(&p, 0, -40, 0, 7));
	CHECK(!cbpos_is(&p, 1, -40, 1, 7));
}

int main(void) {
	test_same_place_other_dimension();
	test_empty_entries_never_match();
	test_full_table();
	test_is();
	printf("test_block_pos: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
