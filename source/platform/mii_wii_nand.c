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

/* MiiKit's miinand.c (source/miikit) as a unit of its own (its static
 * helpers share names with the other MiiKit files). Wii only. */

#ifdef PLATFORM_WII
/* before any system header: -std=c99 hides usleep, and MiiKit uses the GNU
 * asm keyword */
#define _DEFAULT_SOURCE
#define asm __asm__

/* third-party code as it is: no pedantic warnings from it */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#include "../miikit/miinand.c"
#pragma GCC diagnostic pop
#else
/* no empty translation unit elsewhere */
typedef int mii_nand_unused;
#endif
