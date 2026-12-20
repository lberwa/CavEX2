/* Tests for the spawner kinds and b1.7.3's EntityId names (spawner_kinds.h) */
typedef int test_spawner_kinds_dummy_t;
#ifdef SPAWNER_KINDS_TESTING
#include <stdio.h>
#include <string.h>

#include "spawner_kinds.h"

static int failures, checks;

#define CHECK(cond)                                                            \
	do {                                                                       \
		checks++;                                                              \
		if(!(cond)) {                                                          \
			failures++;                                                        \
			printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
		}                                                                      \
	} while(0)

int main(void) {
	CHECK(spawner_kind_of_entity("Creeper") == SPAWNER_TYPE_CREEPER);
	CHECK(spawner_kind_of_entity("Pig") == SPAWNER_TYPE_PIG);
	CHECK(spawner_kind_of_entity("Sheep") == SPAWNER_TYPE_SHEEP);
	CHECK(spawner_kind_of_entity("Zombie") == SPAWNER_TYPE_ZOMBIE);
	/* what CavEX cannot spawn */
	CHECK(spawner_kind_of_entity("Skeleton") == SPAWNER_TYPE_NONE);
	CHECK(spawner_kind_of_entity("Spider") == SPAWNER_TYPE_NONE);
	CHECK(spawner_kind_of_entity("") == SPAWNER_TYPE_NONE);

	CHECK(!strcmp(spawner_entity_of_kind(SPAWNER_TYPE_CREEPER), "Creeper"));
	CHECK(!strcmp(spawner_entity_of_kind(SPAWNER_TYPE_PIG), "Pig"));
	CHECK(!strcmp(spawner_entity_of_kind(SPAWNER_TYPE_SHEEP), "Sheep"));
	CHECK(!strcmp(spawner_entity_of_kind(SPAWNER_TYPE_ZOMBIE), "Zombie"));
	CHECK(spawner_entity_of_kind(SPAWNER_TYPE_NONE) == NULL);
	CHECK(spawner_entity_of_kind(13) == NULL);

	printf("test_spawner_kinds: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
#endif
