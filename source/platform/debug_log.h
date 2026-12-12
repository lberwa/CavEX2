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

/* On-screen log. On the DS(i) the lines go to the text console on the bottom
 * screen, prefixed with the seconds since boot; safe to call from any
 * thread. On other platforms DLOG() compiles to nothing.
 *
 * The bottom console is 32 columns wide, keep messages short. */

#ifdef PLATFORM_DS
void debug_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
#define DLOG(...) debug_log(__VA_ARGS__)
/* used heap memory in KiB */
unsigned debug_log_heap_kib(void);
#else
#define DLOG(...) ((void)0)
#endif

#endif
