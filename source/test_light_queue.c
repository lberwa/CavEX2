/* Tests for lighting_updates_drop_section(): queued light updates of a section
 * that gets unloaded must leave the queue, the others keep their order. */
typedef int test_light_queue_dummy_t;
#ifdef LIGHT_QUEUE_TESTING
#include <stdio.h>

#include "lighting.h"

static int failures, checks;

#define CHECK(cond)                                                            \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
		}                                                                      \
	} while(0)

static void push(struct stack* q, w_coord_t x, w_coord_t y, w_coord_t z) {
	stack_push(q, &(struct world_modification_entry) {.x = x, .y = y, .z = z});
}

static struct world_modification_entry at(struct stack* q, size_t i) {
	struct world_modification_entry e;
	stack_at(q, &e, i);
	return e;
}

static void test_drops_only_that_section(void) {
	struct stack q;
	stack_create(&q, 4, sizeof(struct world_modification_entry));
	push(&q, -23, 38, 17); /* section (-2, 1) */
	push(&q, 5, 10, 5);    /* section (0, 0) */
	push(&q, -17, 2, 31);  /* section (-2, 1) */
	push(&q, -16, 2, 31);  /* section (-1, 1) */

	size_t dropped = lighting_updates_drop_section(&q, -2, 1);

	CHECK(dropped == 2);
	CHECK(stack_size(&q) == 2);
	CHECK(at(&q, 0).x == 5 && at(&q, 0).z == 5);
	CHECK(at(&q, 1).x == -16 && at(&q, 1).z == 31);
	stack_destroy(&q);
}

static void test_empty_queue(void) {
	struct stack q;
	stack_create(&q, 4, sizeof(struct world_modification_entry));
	CHECK(lighting_updates_drop_section(&q, 0, 0) == 0);
	CHECK(stack_size(&q) == 0);
	stack_destroy(&q);
}

static void test_new_entries_after_drop(void) {
	struct stack q;
	stack_create(&q, 2, sizeof(struct world_modification_entry));
	push(&q, 0, 0, 0);
	push(&q, 1, 0, 0);
	lighting_updates_drop_section(&q, 0, 0);
	CHECK(stack_empty(&q));
	push(&q, 40, 3, 40);
	CHECK(stack_size(&q) == 1 && at(&q, 0).x == 40);
	stack_destroy(&q);
}

int main(void) {
	test_drops_only_that_section();
	test_empty_queue();
	test_new_entries_after_drop();
	printf("test_light_queue: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
