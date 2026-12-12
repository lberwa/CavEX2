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
/* set after a failed assert: other threads must not scroll the message away */
static volatile bool debug_log_frozen = false;

void debug_log(const char* fmt, ...) {
	if(debug_log_frozen)
		return;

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

/* Replaces newlib's handler: a failed assert() would call abort() and return
 * to the system menu before the message can be read. Print it on the bottom
 * screen and stop instead. */
void __assert_func(const char* file, int line, const char* func,
				   const char* expr) {
	/* strip the directories, the console is only 32 columns wide */
	const char* name = file;
	for(const char* c = file; c && *c; c++) {
		if(*c == '/' || *c == '\\')
			name = c + 1;
	}

	debug_log_frozen = true;
	mutexLock(&debug_log_mutex); /* wait for a line being printed */
	iprintf("\n*** ASSERTION FAILED ***\n%s:%d\n%s()\n%s\n", name ? name : "?",
			line, func ? func : "?", expr ? expr : "?");
	mutexUnlock(&debug_log_mutex);

	while(1)
		swiWaitForVBlank();
}

void _exit(int status);

/* Shows why the program ends and waits for START, so that the message can
 * be read (otherwise the loader menu appears at once). caller is the return
 * address, resolve it with arm-none-eabi-addr2line -e cavex2.elf. */
static void __attribute__((noreturn))
debug_log_halt(const char* what, int status, void* caller) {
	debug_log_frozen = true;
	mutexLock(&debug_log_mutex);
	iprintf("\n*** %s(%d) ***\ncalled from %p\nSTART: quit\n", what, status,
			caller);
	mutexUnlock(&debug_log_mutex);

	while(1) {
		swiWaitForVBlank();
		scanKeys();
		if(keysDown() & KEY_START)
			_exit(status);
	}
}

/* newlib's abort() ends the program without a message; it is also reached
 * through std::terminate (e.g. a failed C++ new). */
void abort(void) {
	debug_log_halt("abort", 1, __builtin_return_address(0));
}

/* exit() replacement: also shows normal quits, START continues to quit. */
void exit(int status) {
	debug_log_halt("exit", status, __builtin_return_address(0));
}

#else

/* keeps the translation unit non-empty on other platforms */
typedef int debug_log_unused;

#endif
