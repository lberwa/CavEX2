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

/* Picks one of the console's Miis (the Mii Channel's 100 slots, Wii only)
 * for the skin builder, or "No Mii". */

#include <stdio.h>
#include <string.h>

#include "../../graphics/gfx_settings.h"
#include "../../graphics/gui_util.h"
#include "../../miikit/mii.h"
#include "../../platform/gfx.h"
#include "../../platform/input.h"
#include "../game_state.h"
#include "screen.h"

#define MP_DESIGN_W 460
#define MP_DESIGN_H 360
#define MP_PLAYER 0
#define MP_COLS 3
#define MP_ROWS 6
#define MP_PAGE (MP_COLS * MP_ROWS)

#define ARG_NONE (-100)
#define ARG_NO_MII (-1)
#define ARG_BACK (-2)
#define ARG_PREV (-3)
#define ARG_NEXT (-4)

static struct {
	uint8_t raw[MII_SIZE];
	char name[MII_NAME_UTF8_MAX];
} miis[MII_DB_SLOTS];
static int mii_count;
static int page;
static char message[96];
static int requested = ARG_NONE;
static struct screen* back_screen;
static void (*on_chosen)(const uint8_t* mii, const char* name);

static void mp_select(int arg) {
	requested = arg;
}

void screen_mii_picker_open(void (*chosen)(const uint8_t* mii,
										   const char* name),
							struct screen* back) {
	on_chosen = chosen;
	back_screen = back;
	mii_count = 0;
	page = 0;
	message[0] = 0;
#ifdef PLATFORM_WII
	/* about 0.7 s */
	mii_db db;
	memset(&db, 0, sizeof(db));
	int r = mii_db_load(&db);
	if(r < 0) {
		snprintf(message, sizeof(message), "No Miis: %s", mii_strerror(r));
	} else {
		for(int i = 0; i < MII_DB_SLOTS; i++) {
			mii m;
			if(mii_db_get(&db, i, &m) != MII_OK)
				continue;
			mii_pack(&m, miis[mii_count].raw);
			mii_get_name(m.name, miis[mii_count].name,
						 sizeof(miis[mii_count].name));
			mii_count++;
		}
		mii_db_free(&db);
		if(!mii_count)
			snprintf(message, sizeof(message), "This Wii has no Miis");
	}
#else
	snprintf(message, sizeof(message), "Miis need a Wii");
#endif
	screen_set(&screen_mii_picker);
}

static void screen_mii_picker_reset(struct screen* s, int width, int height) {
	gutil_button_new_menu();
	input_pointer_enable(true);
	gstate_set_capture_input_all(false);
	requested = ARG_NONE;
}

static void screen_mii_picker_update(struct screen* s, float dt) {
	if(requested == ARG_NONE && input_pressed(IB_BACK, MP_PLAYER))
		requested = ARG_BACK;
	if(requested == ARG_NONE)
		return;
	int r = requested;
	requested = ARG_NONE;
	int pages = (mii_count + MP_PAGE - 1) / MP_PAGE;

	if(r == ARG_BACK) {
		screen_set(back_screen);
	} else if(r == ARG_NO_MII) {
		on_chosen(NULL, NULL);
		screen_set(back_screen);
	} else if(r == ARG_PREV || r == ARG_NEXT) {
		if(pages > 0)
			page = (page + (r == ARG_NEXT ? 1 : pages - 1)) % pages;
	} else if(r >= 0 && r < mii_count) {
		on_chosen(miis[r].raw, miis[r].name);
		screen_set(back_screen);
	}
}

static void screen_mii_picker_render2D(struct screen* s, int width,
									   int height) {
	gutil_bg();

	float px, py, pa;
	bool ptr = screen_pointer_local(MP_PLAYER, width, height, &px, &py, &pa);
	float ptr_x = px, ptr_y = py;

	int vw, vh;
	gutil_fit_begin(width, height, MP_DESIGN_W, MP_DESIGN_H, &vw, &vh);
	gutil_fit_pointer(&px, &py);
	gutil_button_reset(MP_PLAYER, ptr, px, py);

	int ox = (vw - MP_DESIGN_W) / 2, oy = (vh - MP_DESIGN_H) / 2;
	gutil_text_fit(vw / 2, oy + 12, "Choose a Mii", 18, vw - 20);
	if(message[0])
		gutil_text_fit(vw / 2, oy + 150, message, 12, vw - 20);

	int bw = 146, bh = 32;
	for(int k = 0; k < MP_PAGE; k++) {
		int i = page * MP_PAGE + k;
		if(i >= mii_count)
			break;
		int col = k % MP_COLS, row = k / MP_COLS;
		gutil_button(ox + 5 + col * (bw + 6), oy + 40 + row * (bh + 6), bw, bh,
					 miis[i].name, mp_select, i, col, row);
	}

	int by = oy + MP_DESIGN_H - 34, w4 = 104;
	gutil_button(ox + 10, by, w4, 28, "<", mp_select, ARG_PREV, 0, MP_ROWS);
	gutil_button(ox + 10 + (w4 + 8), by, w4, 28, ">", mp_select, ARG_NEXT, 1,
				 MP_ROWS);
	gutil_button(ox + 10 + 2 * (w4 + 8), by, w4, 28, "No Mii", mp_select,
				 ARG_NO_MII, 2, MP_ROWS);
	gutil_button(ox + 10 + 3 * (w4 + 8), by, w4, 28, "Back", mp_select,
				 ARG_BACK, 3, MP_ROWS);

	gutil_button_update();
	gutil_button_render();
	gutil_fit_end(width, height);

	int icon_offset = 32;
	icon_offset += gutil_control_icon(icon_offset, IB_GUI_CLICK, "Select");
	icon_offset += gutil_control_icon(icon_offset, IB_BACK, "Back");

	if(ptr) {
		gfx_bind_texture_virtual(&texture_pointer);
		gutil_texquad_rt_any(ptr_x, ptr_y, glm_rad(pa), 0, 0, 256, 256,
							 48 * GFX_GUI_SCALE, 48 * GFX_GUI_SCALE);
	}
}

struct screen screen_mii_picker = {
	.reset = screen_mii_picker_reset,
	.update = screen_mii_picker_update,
	.render2D = screen_mii_picker_render2D,
	.render3D = NULL,
	.render_world = false,
};
