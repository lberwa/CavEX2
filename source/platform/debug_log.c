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

#include "debug_log.h"

#ifdef PLATFORM_DS

#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>

#include <nds.h>

#include "time.h"

static Mutex debug_log_mutex;
static bool debug_log_time_init = false;
static ptime_t debug_log_start;

void debug_log(const char* fmt, ...) {
	char line[96];
	va_list args;

	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);

	mutexLock(&debug_log_mutex);

	if(!debug_log_time_init) {
		debug_log_start = time_get();
		debug_log_time_init = true;
	}

	int32_t ms = time_diff_ms(debug_log_start, time_get());
	iprintf("%3ld.%01ld %s\n", (long)(ms / 1000), (long)((ms / 100) % 10),
			line);

	mutexUnlock(&debug_log_mutex);
}

unsigned debug_log_heap_kib(void) {
	struct mallinfo mi = mallinfo();
	return (unsigned)(mi.uordblks / 1024);
}

#else

/* keeps the translation unit non-empty on other platforms */
typedef int debug_log_unused;

#endif
