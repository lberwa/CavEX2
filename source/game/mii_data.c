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

/* MiiKit's Mii data (source/miikit/mii.c): unpacking and checking the
 * 74-byte Mii on every platform; the Wii also reads its Mii database. */

#ifdef PLATFORM_WII
/* -std=c99 hides usleep (a BSD/XSI function) in newlib's unistd.h; this
 * public feature macro shows it again with its own prototype */
#define _DEFAULT_SOURCE
/* MiiKit reads r13 with the GNU keyword, which -std=c99 does not know */
#define asm __asm__
#else
#define MII_NO_OGC
#endif

/* third-party code as it is: no pedantic warnings from it */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include "../miikit/mii.c"
#pragma GCC diagnostic pop
