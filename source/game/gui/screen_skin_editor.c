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

/* Skin builder: the player picks hair, face, clothes ... from templates and
 * colours; a turning 3D preview shows the result. Saved as the player's skin
 * file (game/skin.h). The same screen on every platform; only reachable
 * outside a world. */

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "../../cglm/cglm.h"
#include "../../graphics/gfx_settings.h"
#include "../../graphics/gui_util.h"
#include "../../graphics/render_model.h"
#include "../../platform/gfx.h"
#include "../../platform/input.h"
#include "../../platform/mii_render.h"
#include "../../platform/texture.h"
#include "../../network/lobby_client.h"
#include "../game_state.h"
#include "../skin.h"
#include "../skin_builder.h"
#include "screen.h"

#define SE_DESIGN_W 460
#define SE_DESIGN_H 360
#define SE_PLAYER 0 /* the player management screens use controller 0 */

#define ARG_NONE (-100)
#define ARG_RANDOM (-1)
#define ARG_RESET (-2)
#define ARG_SAVE (-3)
#define ARG_CANCEL (-4)
#define ARG_MII (-5)
/* row buttons: ARG_ROW + category * 4 + action */
#define ARG_ROW 0
enum { ACT_PART_PREV, ACT_PART_NEXT, ACT_COLOR_PREV, ACT_COLOR_NEXT };

static struct screen* back_screen;
static char player_id[65];
static char title[64];
static char message[300];
static struct skin_recipe recipe;
static struct tex_gfx preview;
static bool preview_ok;
static bool dirty;
static float yaw, pitch;
/* once the player turned the preview, it stops turning by itself */
static bool turned;
static bool dragging;
static float drag_x, drag_y;
static int requested = ARG_NONE;
static char row_labels[SKIN_CAT_COUNT][32];
/* the Mii the skin is made from (Wii); drawn round where possible */
static bool has_mii;
static uint8_t mii_data[SKIN_MII_LEN];
static char mii_label[48];

static void se_select(int arg) {
	requested = arg;
}

static void preview_free(void) {
	if(preview_ok)
		tex_gfx_unload(&preview);
	preview_ok = false;
}

static void preview_update(void) {
	if(!dirty)
		return;
	dirty = false;
	preview_free();
	uint8_t* rgba = malloc(SKIN_W * SKIN_H * 4);
	if(!rgba)
		return;
	skin_compose(&recipe, rgba);
	memset(&preview, 0, sizeof(preview));
	tex_gfx_load(&preview, rgba, SKIN_W, SKIN_H, TEX_FMT_RGBA16, false);
	preview_ok = true;
}

static void leave(void) {
	preview_free();
	skin_parts_free();
	screen_set(back_screen);
}

void screen_skin_editor_open(const char* id, const char* name,
							 struct screen* back) {
	back_screen = back;
	snprintf(player_id, sizeof(player_id), "%s", id);
	snprintf(title, sizeof(title), "Skin: %s", name);
	message[0] = 0;

	char file[256];
	snprintf(file, sizeof(file), "%s/skin_parts.png",
			 config_read_string(&gstate.config_user, "paths.texturepack",
								"assets"));
	if(skin_parts_load(file) == 0)
		snprintf(message, sizeof(message), "No templates found in %s", file);
	if(!skin_load_recipe(player_id, &recipe))
		skin_recipe_default(&recipe);
	has_mii = skin_load_mii(player_id, mii_data);
	if(has_mii) {
		mii_render_prepare(mii_data);
		/* a PC draws it from the finished Mii a Wii made */
		uint8_t* parts;
		size_t parts_len;
		if(skin_load_parts(player_id, &parts, &parts_len)) {
			mii_render_set_parts(mii_data, parts, parts_len);
			free(parts);
		}
	}
	snprintf(mii_label, sizeof(mii_label), "%s", has_mii ? "Mii: chosen" : "Mii ...");
	yaw = 30.0F;
	pitch = -10.0F;
	turned = false;
	dragging = false;
	dirty = true;
	screen_set(&screen_skin_editor);
}

/* from the Mii picker */
static void mii_chosen(const uint8_t* mii, const char* name) {
	if(mii && !skin_mii_valid(mii)) {
		snprintf(message, sizeof(message), "%s cannot be used: %s", name,
				 skin_mii_problem(mii));
		return;
	}
	message[0] = 0;
	has_mii = mii != NULL;
	if(has_mii) {
		memcpy(mii_data, mii, SKIN_MII_LEN);
		mii_render_prepare(mii_data);
		/* the skin for consoles that cannot draw the Mii */
		skin_recipe_from_mii(mii, &recipe);
		dirty = true;
		snprintf(mii_label, sizeof(mii_label), "Mii: %s", name);
	} else {
		snprintf(mii_label, sizeof(mii_label), "Mii ...");
	}
}

static void cycle(uint8_t* v, int count, int step) {
	if(count <= 0)
		return;
	int n = ((int)*v + step) % count;
	*v = (uint8_t)(n < 0 ? n + count : n);
}

static void screen_skin_editor_reset(struct screen* s, int width, int height) {
	gutil_button_new_menu();
	input_pointer_enable(true);
	gstate_set_capture_input_all(false);
	requested = ARG_NONE;
}

static void screen_skin_editor_update(struct screen* s, float dt) {
	/* dragging with the pointer or the shoulder buttons turn the preview;
	 * until then it turns slowly by itself */
	if(input_held(IB_SCROLL_LEFT, SE_PLAYER)) {
		yaw -= 120.0F * dt;
		turned = true;
	} else if(input_held(IB_SCROLL_RIGHT, SE_PLAYER)) {
		yaw += 120.0F * dt;
		turned = true;
	} else if(!turned && !dragging) {
		yaw += 25.0F * dt;
	}
	yaw = fmodf(yaw, 360.0F);
	if(yaw < 0.0F)
		yaw += 360.0F;

	if(requested == ARG_NONE && input_pressed(IB_BACK, SE_PLAYER))
		requested = ARG_CANCEL;
	if(requested == ARG_NONE)
		return;
	int r = requested;
	requested = ARG_NONE;

	if(r == ARG_CANCEL) {
		leave();
	} else if(r == ARG_SAVE) {
		uint8_t* rgba = malloc(SKIN_W * SKIN_H * 4);
		bool ok = rgba != NULL;
		if(ok) {
			skin_compose(&recipe, rgba);
			ok = skin_save(player_id, rgba, &recipe, has_mii ? mii_data : NULL);
			free(rgba);
		}
		/* the finished Mii for consoles without the Mii faces (Wii only) */
		uint8_t* parts;
		size_t parts_len;
		if(ok && has_mii && mii_render_export(mii_data, &parts, &parts_len)) {
			skin_save_parts(player_id, parts, parts_len);
			free(parts);
		}
		if(ok)
			lobby_client_skin_saved(player_id);
		if(ok)
			leave();
		else
			snprintf(message, sizeof(message), "Could not save the skin");
	} else if(r == ARG_MII) {
		screen_mii_picker_open(mii_chosen, &screen_skin_editor);
	} else if(r == ARG_RANDOM) {
		static uint32_t counter;
		counter += 0x9E3779B9u;
		skin_recipe_random(&recipe, (uint32_t)time(NULL) ^ counter);
		dirty = true;
	} else if(r == ARG_RESET) {
		skin_recipe_default(&recipe);
		dirty = true;
	} else if(r >= ARG_ROW && r < ARG_ROW + SKIN_CAT_COUNT * 4) {
		enum skin_cat c = (enum skin_cat)((r - ARG_ROW) / 4);
		int act = (r - ARG_ROW) % 4;
		if(act == ACT_PART_PREV || act == ACT_PART_NEXT)
			cycle(&recipe.part[c], skin_parts_count(c),
				  act == ACT_PART_NEXT ? 1 : -1);
		else
			cycle(&recipe.color[c], skin_palette_count(c),
				  act == ACT_COLOR_NEXT ? 1 : -1);
		dirty = true;
	}
}

static void render_preview(int ox, int oy) {
	preview_update();
#ifdef GFX_3D_ELEMENTS
	mat4 view;
	glm_mat4_identity(view);
	glm_translate(view, (vec3) {ox + 105.0F, oy + 180.0F, 0.0F});
	glm_scale(view, (vec3) {6.0F, -6.0F, 1.0F});
	glm_rotate_x(view, glm_rad(pitch), view);
	glm_rotate_y(view, glm_rad(yaw), view);
	glm_translate(view, (vec3) {0.0F, 10.0F, 0.0F});

	/* a depth range of its own in front: on the Wii the depth buffer still
	 * holds the background panorama, which hid parts of the model */
	gfx_depth_range(0.0F, 0.1F);
	gfx_write_buffers(true, true, true);
	render_model_player(view, preview_ok ? &preview : NULL,
						has_mii ? mii_data : NULL, 0.0F, 0.0F, 0.0F, 0.0F,
						NULL, NULL, NULL, NULL, NULL);
	gfx_write_buffers(true, false, false);
	gfx_depth_range(0.0F, 1.0F);
	gfx_matrix_modelview(GLM_MAT4_IDENTITY);
#endif
}

/* the pointer (design coordinates) turns the preview while dragged on it */
static void drag_preview(bool ptr, float px, float py, int ox, int oy) {
	if(!ptr || !input_held(IB_GUI_CLICK, SE_PLAYER)) {
		dragging = false;
		return;
	}
	if(!dragging) {
		/* a drag starts on the preview area (no buttons there) */
		bool inside = px >= ox && px < ox + 195 && py >= oy + 56
			&& py < oy + SE_DESIGN_H - 40;
		if(!inside)
			return;
		dragging = true;
		turned = true;
	} else {
		yaw += (px - drag_x) * 1.2F;
		pitch += (py - drag_y) * 0.6F;
		if(pitch > 45.0F)
			pitch = 45.0F;
		if(pitch < -45.0F)
			pitch = -45.0F;
	}
	drag_x = px;
	drag_y = py;
}

static void render_rows(int ox, int oy) {
	int x0 = ox + 200, top = oy + 40, pitch = 30, bh = 26;
	for(int c = 0; c < SKIN_CAT_COUNT; c++) {
		int y = top + c * pitch;
		int arg = ARG_ROW + c * 4;
		int parts = skin_parts_count(c);
		gutil_button(x0, y, 26, bh, "<", se_select, arg + ACT_PART_PREV, 0, c);
		if(parts > 1)
			snprintf(row_labels[c], sizeof(row_labels[c]), "%s %d/%d",
					 skin_cat_name(c), recipe.part[c] % parts + 1, parts);
		else
			snprintf(row_labels[c], sizeof(row_labels[c]), "%s",
					 skin_cat_name(c));
		gutil_text_fit(x0 + 26 + 66, y + 8, row_labels[c], 12, 128);
		gutil_button(x0 + 158, y, 26, bh, ">", se_select, arg + ACT_PART_NEXT,
					 1, c);

		uint8_t rgb[3];
		if(skin_palette_color(c, recipe.color[c], rgb)) {
			gutil_button(x0 + 196, y, 26, bh, "<", se_select,
						 arg + ACT_COLOR_PREV, 2, c);
			gutil_rect(x0 + 226, y + 4, 22, bh - 8, rgb[0], rgb[1], rgb[2],
					   255);
			gutil_button(x0 + 252, y, 26, bh, ">", se_select,
						 arg + ACT_COLOR_NEXT, 3, c);
		}
	}
}

static void screen_skin_editor_render2D(struct screen* s, int width,
										int height) {
	gutil_bg();
	gutil_bg_panorama();

	float px, py, pa;
	bool ptr = screen_pointer_local(SE_PLAYER, width, height, &px, &py, &pa);
	float ptr_x = px, ptr_y = py;

	int vw, vh;
	gutil_fit_begin(width, height, SE_DESIGN_W, SE_DESIGN_H, &vw, &vh);
	gutil_fit_pointer(&px, &py);
	gutil_button_reset(SE_PLAYER, ptr, px, py);

	/* the design area, centred in the screen */
	int ox = (vw - SE_DESIGN_W) / 2, oy = (vh - SE_DESIGN_H) / 2;
	gutil_text_fit(vw / 2, oy + 12, title, 18, vw - 20);
	if(message[0])
		gutil_text_fit(vw / 2, oy + 312, message, 12, vw - 20);

	drag_preview(ptr, px, py, ox, oy);
	render_preview(ox, oy);
	render_rows(ox, oy);

	int bx = ox + 10, by = oy + SE_DESIGN_H - 34, bw = 104, bh = 28;
	int row = SKIN_CAT_COUNT;
	gutil_button(bx, by, bw, bh, "Random", se_select, ARG_RANDOM, 0, row);
	gutil_button(bx + bw + 8, by, bw, bh, "Reset", se_select, ARG_RESET, 1,
				 row);
	gutil_button(bx + 2 * (bw + 8), by, bw, bh, "Save", se_select, ARG_SAVE,
				 2, row);
	gutil_button(bx + 3 * (bw + 8), by, bw, bh, "Cancel", se_select,
				 ARG_CANCEL, 3, row);
#ifdef PLATFORM_WII
	/* above the preview: one of the console's Miis */
	gutil_button(ox + 15, oy + 28, 170, 24, mii_label, se_select, ARG_MII, 0,
				 row + 1);
#endif

	gutil_button_update();
	gutil_button_render();
	gutil_fit_end(width, height);

	int icon_offset = 32;
	icon_offset += gutil_control_icon(icon_offset, IB_GUI_CLICK, "Select");
	icon_offset += gutil_control_icon(icon_offset, IB_SCROLL_LEFT, "Turn");
	icon_offset += gutil_control_icon(icon_offset, IB_BACK, "Cancel");

	if(ptr) {
		gfx_bind_texture_virtual(&texture_pointer);
		gutil_texquad_rt_any(ptr_x, ptr_y, glm_rad(pa), 0, 0, 256, 256,
							 48 * GFX_GUI_SCALE, 48 * GFX_GUI_SCALE);
	}
}

struct screen screen_skin_editor = {
	.reset = screen_skin_editor_reset,
	.update = screen_skin_editor_update,
	.render2D = screen_skin_editor_render2D,
	.render3D = NULL,
	.render_world = false,
};
