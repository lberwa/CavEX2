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

#ifndef BIG_BSS_H
#define BIG_BSS_H

/* Marks large zero-initialized static buffers.
 *
 * On the DSi the ARM9 binary is split: the DS-mode part must fit into the
 * 4 MiB main RAM of the original DS (3.5 MiB usable), everything in the
 * ".twl_bss" section is placed in the extended 16 MiB DSi main RAM and is only
 * available in DSi mode. Large buffers go there so the DS-mode part stays
 * small. On other platforms the macro expands to nothing. */
#ifdef PLATFORM_DS
#define BIG_BSS __attribute__((section(".twl_bss")))
#else
#define BIG_BSS
#endif

#endif
