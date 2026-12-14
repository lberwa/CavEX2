/*
	Copyright (c) 2022 ByteBit/xtreme8000

	This file is part of CavEX2.

	CavEX2 is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	CavEX2 is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with CavEX2.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef CHUNK_MESHER_H
#define CHUNK_MESHER_H

#include <stdbool.h>

#ifdef PLATFORM_DS
/* A queued build takes about 0.2-0.3 s on the DSi: a short queue keeps the
 * delay before a changed chunk is meshed low (and saves the RPC slots). With
 * two, a chunk with a dug or placed block waits for one build at most. */
#define CHUNK_MESHER_QLENGTH 2
#else
#define CHUNK_MESHER_QLENGTH 8
#endif

struct chunk;

void chunk_mesher_init(void);
void chunk_mesher_receive(void);
bool chunk_mesher_send(struct chunk* c);

/* debug counters (see chunk_mesher.c) for the in-game overlay */
extern volatile unsigned long chunk_mesher_dbg_sent;
extern volatile unsigned long chunk_mesher_dbg_failed;
extern volatile unsigned long chunk_mesher_dbg_recv;
extern volatile unsigned long chunk_mesher_dbg_built;

/* Mesher-Thread-Stats für die Debug-Anzeige */
extern volatile float chunk_mesher_stat_ms_per_build;
extern volatile float chunk_mesher_stat_builds_per_sec;
extern volatile int   chunk_mesher_stat_queue_depth;

#endif
