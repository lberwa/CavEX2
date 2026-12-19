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

#ifndef DEBUG_LOG_H
#define DEBUG_LOG_H

/* On-screen log. On the DS(i) the bottom screen shows the GUI, so the log
 * is off unless a text console was set up with debug_log_console_init
 * (fatal errors set one up themselves). Lines are prefixed with the seconds
 * since boot; safe to call from any thread. On other platforms DLOG()
 * compiles to nothing.
 *
 * The bottom console is 32 columns wide, keep messages short. */

#ifdef PLATFORM_DS
void debug_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
#define DLOG(...) debug_log(__VA_ARGS__)
/* used heap memory in KiB */
unsigned debug_log_heap_kib(void);
/* Heap memory still available for malloc in KiB (free list plus the part
 * of the heap never handed out) and the total heap size in KiB. */
void debug_log_heap_free(unsigned* free_kib, unsigned* total_kib);
/* Marks the following exit() as the normal end of the program (return from
 * main); any other exit() call is reported on the bottom screen. */
void debug_log_allow_exit(void);
/* Starts a thread at the lowest priority that measures how much CPU time is
 * left over (it only runs when every other thread waits) and logs it every
 * 3 s together with the CPU clock: "idle 35% 134MHz". */
void debug_log_idle_monitor_start(int fast_cpu);
/* Shows "*** what(value) ***" with the caller address on the bottom screen
 * and waits for START, then ends the program. */
void debug_log_fatal(const char* what, int value, void* caller)
	__attribute__((noreturn));
/* Sets up the text console on the bottom screen and stops the screen
 * switching of the GUI (for messages the game cannot continue without);
 * the log is printed from then on. */
void debug_log_console_show(void);
/* Ends a console set up by debug_log_console_show before the GUI takes the
 * bottom screen again (its VRAM would overlap the GUI's); logging stops. */
void debug_log_console_hide(void);

/* Splits the bottom screen console: the top DEBUG_LOG_STATUS_ROWS rows are
 * a fixed status area (overwritten every frame, e.g. the debug overlay),
 * below a separator the log scrolls. log_console is the console returned by
 * consoleInit. */
#define DEBUG_LOG_STATUS_ROWS 12
struct PrintConsole;
void debug_log_console_init(struct PrintConsole* log_console);
/* writes text into a status row (cut to the console width) */
void debug_log_status_line(int row, const char* text);
/* blanks the status rows from row to the end of the status area */
void debug_log_status_clear_from(int row);
#else
#define DLOG(...) ((void)0)
#endif

#endif
