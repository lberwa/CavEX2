/*
	Copyright (c) 2026 lberwa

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


#include "../../graphics/gui_util.h"
#include "../../graphics/gfx_settings.h"
#include "../../network/server_local.h"
#include "../../platform/gfx.h"
#include "../../platform/input.h"
#include "../game_state.h"

static void screen_gworld_reset(struct screen* s, int width, int height) {
	input_pointer_enable(true);

	gstate_set_capture_input_all(false);
	gstate.gen_debug.built = 0;
	gstate.gen_debug.chunks_per_sec = 0.0f;
	gstate.gen_debug.percent = 0;
	gstate.gen_debug.active = false;

	/* wait for a fresh "world ready" signal; a stale world_loaded from a
	 * previous session would otherwise jump straight into the game */
	gstate.world_loaded = false;
}

static float screen_gworld_progress(void) {
	int vd = gstate.settings.view_distance;
	if(vd < MIN_VIEW_DISTANCE)
		vd = MIN_VIEW_DISTANCE;
	if(vd > MAX_VIEW_DISTANCE)
		vd = MAX_VIEW_DISTANCE;

	int target = 0;
	for(int z = -vd; z <= vd; z++) {
		for(int x = -vd; x <= vd; x++) {
			if(x * x + z * z <= VIEW_RADIUS2(vd))
				target++;
		}
	}
	if(target < 1)
		target = 1;

	float current = (float)gstate.gen_debug.built;
	if(gstate.gen_debug.active)
		current += (float)gstate.gen_debug.percent / 100.0f;
#ifdef PLATFORM_DS
	/* The DS starts a new world once the 3x3 columns around the spawn exist
	 * (with land in reach, see server_local.c). Measured against the whole
	 * view area the bar crept to a third and then jumped: the first 9
	 * columns fill 85 %, further ones (no land yet) the rest. */
	const float spawn_columns = 9.0f;
	float progress;
	if(current < spawn_columns || target <= (int)spawn_columns)
		progress = 0.85f * current / spawn_columns;
	else
		progress = 0.85f
			+ 0.15f * (current - spawn_columns)
				/ ((float)target - spawn_columns);
#else
	float progress = current / (float)target;
#endif
	if(progress < 0.0f)
		progress = 0.0f;
	if(progress > 1.0f)
		progress = 1.0f;
	return progress;
}

static void screen_gworld_update(struct screen* s, float dt) {
	if(gstate.world_loaded)
		screen_set(&screen_ingame);
}

#ifdef PLATFORM_DS
/* the panorama shows on the top screen, this screen on the bottom one */
static void screen_gworld_render3D(struct screen* s, mat4 view) {
	gutil_bg_panorama();
}
#endif

static void screen_gworld_render2D(struct screen* s, int width, int height) {
	gutil_bg();

	gutil_text((width - gutil_font_width("Generating level", 8 * GFX_GUI_SCALE)) / 2,
			   height / 2 - 20 * GFX_GUI_SCALE, "Generating level", 8 * GFX_GUI_SCALE, true);

	gutil_text((width - gutil_font_width("Building a new World", 8 * GFX_GUI_SCALE)) / 2,
			   height / 2 + 4 * GFX_GUI_SCALE, "Building terrain", 8 * GFX_GUI_SCALE, true);

	gutil_text(2 * GFX_GUI_SCALE, height - 2 * GFX_GUI_SCALE - (9 * GFX_GUI_SCALE) * 2, 
                    "Licensed under GPLv3", 8 * GFX_GUI_SCALE, true);
	gutil_text(2 * GFX_GUI_SCALE, height - 2 * GFX_GUI_SCALE - (9 * GFX_GUI_SCALE) * 1, 
                    "Copyright (c) 2023-2026 ByteBit/xtreme8000, lberwa", 8 * GFX_GUI_SCALE, true);

	float progress = screen_gworld_progress();

	gfx_texture(false);
	gutil_texquad_col((width - 100 * GFX_GUI_SCALE) / 2, height / 2 + 16 * GFX_GUI_SCALE, 0, 0, 0, 0, 100 * GFX_GUI_SCALE, 4 * GFX_GUI_SCALE,
					  128, 128, 128, 255);
	gutil_texquad_col((width - 100 * GFX_GUI_SCALE) / 2, height / 2 + 16 * GFX_GUI_SCALE, 0, 0, 0, 0,
					  100 * GFX_GUI_SCALE * progress, 4 * GFX_GUI_SCALE, 128, 255, 128, 255);
	gfx_texture(true);
}

struct screen screen_generate_world = {
	.reset = screen_gworld_reset,
	.update = screen_gworld_update,
	.render2D = screen_gworld_render2D,
#ifdef PLATFORM_DS
	.render3D = screen_gworld_render3D,
#else
	.render3D = NULL,
#endif
	.render_world = false,
};
