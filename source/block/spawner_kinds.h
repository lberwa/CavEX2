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

#ifndef SPAWNER_KINDS_H
#define SPAWNER_KINDS_H

#include <stddef.h>
#include <string.h>

/* What a mob spawner spawns: its block metadata in CavEX. b1.7.3 keeps the
 * mob in the spawner's block entity instead (MobSpawner.EntityId). */
enum spawner_type {
	SPAWNER_TYPE_NONE = 0,
	SPAWNER_TYPE_CREEPER = 1,
	SPAWNER_TYPE_PIG = 2,
	SPAWNER_TYPE_SHEEP = 3,
	SPAWNER_TYPE_ZOMBIE = 4,
};

static const char* const spawner_entity_names[] = {
	NULL, "Creeper", "Pig", "Sheep", "Zombie",
};

/* b1.7.3's EntityId of a kind; NULL for none or unknown */
static inline const char* spawner_entity_of_kind(unsigned kind) {
	return kind < sizeof(spawner_entity_names) / sizeof(*spawner_entity_names)
		? spawner_entity_names[kind]
		: NULL;
}

/* the kind of an EntityId; SPAWNER_TYPE_NONE for a mob CavEX cannot spawn */
static inline enum spawner_type spawner_kind_of_entity(const char* name) {
	for(unsigned k = 1;
		k < sizeof(spawner_entity_names) / sizeof(*spawner_entity_names); k++)
		if(!strcmp(spawner_entity_names[k], name))
			return (enum spawner_type)k;
	return SPAWNER_TYPE_NONE;
}

#endif
