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

/* set after a failed assert: other threads must not scroll the message away */
static volatile bool debug_log_frozen = false;
static Mutex debug_log_mutex;
static PrintConsole* debug_log_console = NULL; /* scrolling log */
static PrintConsole debug_log_status;          /* fixed status rows */
static bool debug_log_split = false;

#define DEBUG_LOG_COLUMNS 32
#define DEBUG_LOG_ROWS 24

void debug_log_console_init(struct PrintConsole* log_console) {
	mutexLock(&debug_log_mutex);
	debug_log_console = log_console;
	debug_log_status = *log_console;
	consoleSetWindow(&debug_log_status, 0, 0, DEBUG_LOG_COLUMNS,
					 DEBUG_LOG_STATUS_ROWS + 1);
	consoleSetWindow(log_console, 0, DEBUG_LOG_STATUS_ROWS + 1,
					 DEBUG_LOG_COLUMNS,
					 DEBUG_LOG_ROWS - DEBUG_LOG_STATUS_ROWS - 1);
	debug_log_split = true;

	/* separator below the status area */
	consoleSelect(&debug_log_status);
	iprintf("\x1b[%d;0H", DEBUG_LOG_STATUS_ROWS);
	for(int k = 0; k < DEBUG_LOG_COLUMNS; k++)
		iprintf("-");
	consoleSelect(log_console);
	mutexUnlock(&debug_log_mutex);
}

static void debug_log_status_write(int row, const char* text) {
	char line[DEBUG_LOG_COLUMNS + 1];
	int n = 0;
	for(; text && text[n] && n < DEBUG_LOG_COLUMNS; n++)
		line[n] = (text[n] >= 32 && text[n] < 127) ? text[n] : ' ';
	for(; n < DEBUG_LOG_COLUMNS; n++)
		line[n] = ' ';
	line[DEBUG_LOG_COLUMNS] = 0;

	/* the last column would wrap the cursor into the next row */
	line[DEBUG_LOG_COLUMNS - 1] = 0;
	iprintf("\x1b[%d;0H%s", row, line);
}

void debug_log_status_line(int row, const char* text) {
	if(!debug_log_split || row < 0 || row >= DEBUG_LOG_STATUS_ROWS
	   || debug_log_frozen)
		return;

	mutexLock(&debug_log_mutex);
	consoleSelect(&debug_log_status);
	debug_log_status_write(row, text);
	consoleSelect(debug_log_console);
	mutexUnlock(&debug_log_mutex);
}

void debug_log_status_clear_from(int row) {
	if(!debug_log_split || debug_log_frozen)
		return;

	mutexLock(&debug_log_mutex);
	consoleSelect(&debug_log_status);
	for(int r = row < 0 ? 0 : row; r < DEBUG_LOG_STATUS_ROWS; r++)
		debug_log_status_write(r, "");
	consoleSelect(debug_log_console);
	mutexUnlock(&debug_log_mutex);
}
/* No console in normal play: the bottom screen shows the GUI (ds/screens.c).
 * A fatal error sets one up on the bottom screen so the message can be
 * read. */
void debug_log_console_show(void) {
	if(debug_log_console)
		return;
	irqSet(IRQ_VBLANK, NULL); /* stop the screen switching */
	lcdMainOnTop();
	vramSetBankC(VRAM_C_LCD); /* would overlap bank H in the sub BG VRAM */
	vramSetBankD(VRAM_D_LCD);
	videoSetModeSub(MODE_0_2D);
	vramSetBankH(VRAM_H_SUB_BG);
	debug_log_console = consoleInit(NULL, 0, BgType_Text4bpp,
									BgSize_T_256x256, 15, 0, false, true);
}

void debug_log_console_hide(void) {
	/* stdout stays hooked to the console: give it a map in RAM, the VRAM
	 * address of its map is the GUI's (bank C) from now on */
	static u16 dummy_map[32 * 32];
	static PrintConsole dummy;
	mutexLock(&debug_log_mutex);
	if(debug_log_console) {
		dummy = *debug_log_console;
		dummy.fontBgMap = dummy_map;
		dummy.fontBgGfx = NULL;
		consoleSelect(&dummy);
	}
	debug_log_console = NULL;
	debug_log_split = false;
	vramSetBankH(VRAM_H_LCD);
	mutexUnlock(&debug_log_mutex);
}

static bool debug_log_time_init = false;
static ptime_t debug_log_start;

void debug_log(const char* fmt, ...) {
	if(debug_log_frozen || !debug_log_console)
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

/* heap bounds set up by calico (newlib's sbrk works between these) */
extern char* fake_heap_start;
extern char* fake_heap_end;
void* sbrk(ptrdiff_t increment);

void debug_log_heap_free(unsigned* free_kib, unsigned* total_kib) {
	struct mallinfo mi = mallinfo();
	char* brk = sbrk(0);
	size_t untouched = (brk != (char*)-1 && fake_heap_end > brk) ?
		(size_t)(fake_heap_end - brk) :
		0;

	*free_kib = (unsigned)((mi.fordblks + untouched) / 1024);
	*total_kib = (unsigned)((size_t)(fake_heap_end - fake_heap_start) / 1024);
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
	debug_log_console_show();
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
	debug_log_console_show();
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

void debug_log_fatal(const char* what, int value, void* caller) {
	debug_log_halt(what, value, caller);
}

static bool debug_log_exit_allowed = false;

void debug_log_allow_exit(void) {
	debug_log_exit_allowed = true;
}

/* --- idle monitor --------------------------------------------------------- */

static Thread debug_log_idle_thread;
static u8 debug_log_idle_stack[1024] __attribute__((aligned(8)));
static bool debug_log_fast_cpu;

/* Spins at the lowest priority. Consecutive tick readings that are close
 * together mean this thread kept the CPU (idle time); a large gap means it
 * was preempted by a busier thread. */
static int debug_log_idle_entry(void* arg) {
	(void)arg;
	u64 idle = 0;
	u64 window_start = tickGetCount();
	u64 last = window_start;
	const u64 gap = TICK_FREQ / 10000; /* 0.1 ms */
	while(1) {
		u64 now = tickGetCount();
		if(now - last < gap)
			idle += now - last;
		last = now;
		if(now - window_start >= TICK_FREQ * 3) {
			DLOG("idle %u%% %s", (unsigned)(idle * 100 / (now - window_start)),
				 debug_log_fast_cpu ? "134MHz" : "67MHz");
			idle = 0;
			window_start = now;
			last = tickGetCount();
		}
	}
	return 0;
}

void debug_log_idle_monitor_start(int fast_cpu) {
	debug_log_fast_cpu = fast_cpu;
	threadPrepare(&debug_log_idle_thread, debug_log_idle_entry, NULL,
				  debug_log_idle_stack + sizeof(debug_log_idle_stack),
				  THREAD_MIN_PRIO);
	threadAttachLocalStorage(&debug_log_idle_thread, NULL);
	threadStart(&debug_log_idle_thread);
}

void __call_exitprocs(int code, void* d);

/* exit() replacement: unexpected calls show a message and wait for START.
 * After debug_log_allow_exit() (the normal return from main) it ends like
 * newlib's exit: atexit handlers, flushing stdio, then _exit. */
void exit(int status) {
	if(!debug_log_exit_allowed)
		debug_log_halt("exit", status, __builtin_return_address(0));

	__call_exitprocs(status, NULL);
	fflush(NULL);
	_exit(status);
}

#else

/* keeps the translation unit non-empty on other platforms */
typedef int debug_log_unused;

#endif
