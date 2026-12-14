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

/* DS only: replaces the throwing operator new. The build has no exceptions,
 * so a failed allocation would end in std::terminate -> abort() with an
 * address inside libstdc++. Report the caller (the code that wanted the
 * memory, resolve with addr2line) and the requested size instead. The
 * nothrow variants are left alone, they return NULL as usual. */

#ifdef PLATFORM_DS

#include <cstdlib>
#include <new>

extern "C" {
#include "debug_log.h"
}

static void* debug_new(std::size_t size, void* caller) {
	void* p = std::malloc(size ? size : 1);
	if(!p)
		debug_log_fatal("new failed", (int)size, caller);
	return p;
}

void* operator new(std::size_t size) {
	return debug_new(size, __builtin_return_address(0));
}

void* operator new[](std::size_t size) {
	return debug_new(size, __builtin_return_address(0));
}

void operator delete(void* p) noexcept {
	std::free(p);
}

void operator delete[](void* p) noexcept {
	std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
	std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept {
	std::free(p);
}

#endif
