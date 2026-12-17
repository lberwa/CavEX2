/*
	Copyright (c) 2023 ByteBit/xtreme8000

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

/* Both screens with one 3D engine (included by ds/gfx.c).
 *
 * Every frame is either a world frame (the main engine with the 3D output
 * on the top screen) or a GUI frame (main engine on the bottom screen). The
 * display capture copies each shown frame into VRAM: world frames into bank
 * C, GUI frames into bank D. The sub engine shows the stored image of the
 * screen the main engine is not on:
 *  - world frame: sub engine on the bottom, bank D as 12 bitmap sprites of
 *    64x64 (2D bitmap mapping, 256 pixels wide, like the capture),
 *  - GUI frame: sub engine on the top, bank C as 16 bit bitmap BG3.
 * A bank is LCDC while it is captured into and mapped to the sub engine
 * while it is shown, so it is never both at once.
 *
 * The switch happens in the VBlank interrupt in which the flushed frame is
 * swapped in. In the main thread it came too late: other threads ran
 * first, and the first scanlines of the next frame showed the banks still
 * unmapped (lines of garbage). */

#define DS_SCREEN_BANK_C 2
#define DS_SCREEN_BANK_D 3

static bool ds_screen_pending_gui; /* type of the frame being built */
static volatile bool ds_screen_shown_gui; /* type of the frame on display */
/* a flushed frame waits for its swap; its type */
static volatile bool ds_screen_swap_pending, ds_screen_swap_gui;
/* Clear color of the frame being built and of the flushed one. The clear
 * color register acts at once on the frame on display (the 3D engine draws
 * it anew every refresh): set while building a GUI frame, the world on the
 * top screen got a black sky until the swap. It is written at the swap. */
static uint16_t ds_screen_clear_pending = 0x8000, ds_screen_clear_swap;

static void ds_screen_clear(uint16_t* bank) {
	for(int k = 0; k < 256 * 192; k++)
		bank[k] = 0x8000; /* opaque black */
}

static void ds_screen_apply(bool gui) {
	if(gui) {
		lcdMainOnBottom();
		vramSetBankD(VRAM_D_LCD);
		vramSetBankC(VRAM_C_SUB_BG);
		REG_DISPCNT_SUB = MODE_5_2D | DISPLAY_BG3_ACTIVE;
	} else {
		lcdMainOnTop();
		vramSetBankC(VRAM_C_LCD);
		vramSetBankD(VRAM_D_SUB_SPRITE);
		REG_DISPCNT_SUB = MODE_5_2D | DISPLAY_SPR_ACTIVE | DISPLAY_SPR_2D
			| DISPLAY_SPR_2D_BMP_256;
	}
	/* the frame just swapped in is shown from the next scanline 0 on: one
	 * capture of it is enough, it stays on screen until the next swap */
	REG_DISPCAPCNT = DCAP_ENABLE | DCAP_MODE(DCAP_MODE_A)
		| DCAP_SRC_A(DCAP_SRC_A_COMPOSITED) | DCAP_SIZE(DCAP_SIZE_256x192)
		| DCAP_BANK(gui ? DS_SCREEN_BANK_D : DS_SCREEN_BANK_C);
	ds_screen_shown_gui = gui;
}

static void ds_screens_vblank(void);

void gfx_ds_screens_init(void) {
	vramSetBankC(VRAM_C_LCD);
	vramSetBankD(VRAM_D_LCD);
	ds_screen_clear(VRAM_C);
	ds_screen_clear(VRAM_D);

	/* BG3: 16 bit bitmap from the start of the sub BG VRAM (bank C) */
	REG_BG3CNT_SUB = BG_BMP16_256x256 | BG_BMP_BASE(0);
	REG_BG3PA_SUB = 1 << 8;
	REG_BG3PB_SUB = 0;
	REG_BG3PC_SUB = 0;
	REG_BG3PD_SUB = 1 << 8;
	REG_BG3X_SUB = 0;
	REG_BG3Y_SUB = 0;

	/* 12 bitmap sprites covering 256x192 of the 256 pixel wide bitmap in
	 * bank D; in 2D bitmap mapping the tile number counts 8x8 cells of
	 * that bitmap */
	for(int k = 0; k < 128; k++) {
		OAM_SUB[k * 4 + 0] = ATTR0_DISABLED;
		OAM_SUB[k * 4 + 1] = 0;
		OAM_SUB[k * 4 + 2] = 0;
	}
	for(int k = 0; k < 12; k++) {
		int x = (k % 4) * 64, y = (k / 4) * 64;
		OAM_SUB[k * 4 + 0] = (uint16_t)(y | ATTR0_BMP | ATTR0_SQUARE);
		OAM_SUB[k * 4 + 1] = (uint16_t)(x | ATTR1_SIZE_64);
		OAM_SUB[k * 4 + 2]
			= (uint16_t)(((y / 8) * 32 + x / 8) | ATTR2_ALPHA(15));
	}

	ds_screen_pending_gui = false;
	ds_screen_apply(false);
	irqSet(IRQ_VBLANK, ds_screens_vblank);
	irqEnable(IRQ_VBLANK);
}

void gfx_ds_screens_frame(bool gui) {
	ds_screen_pending_gui = gui;
}

bool gfx_ds_screens_gui_shown(void) {
	return ds_screen_shown_gui;
}

static void ds_screens_vblank(void) {
	if(!ds_screen_swap_pending)
		return;
	/* Was the flushed frame swapped in? After SwapBuffers the geometry
	 * engine stays busy until the swap in VBlank, so not busy means
	 * swapped; the flag clears a moment after the VBlank starts, wait a few
	 * lines for it. The counters alone were not enough: they also read 0
	 * right after the flush while the engine had not processed the frame's
	 * commands yet, the switch came a frame early (a GUI frame's black
	 * clear color on the world, the world on the bottom screen). */
	while(GFX_BUSY && REG_VCOUNT < 196)
		;
	if(!GFX_BUSY && DS_POLYGON_COUNT == 0 && DS_VERTEX_COUNT == 0) {
		ds_screen_swap_pending = false;
		glClearColor(ds_screen_clear_swap & 31, (ds_screen_clear_swap >> 5) & 31,
					 (ds_screen_clear_swap >> 10) & 31, 31);
		ds_screen_apply(ds_screen_swap_gui);
	}
}

/* Right before the frame is flushed (SwapBuffers sent). */
static void ds_screens_flushed(void) {
	/* the frame before must be on screen first, its type would be lost */
	for(int k = 0; k < 4 && ds_screen_swap_pending; k++)
		swiWaitForVBlank();
	ds_screen_swap_gui = ds_screen_pending_gui;
	ds_screen_clear_swap = ds_screen_clear_pending;
	ds_screen_swap_pending = true;
}
