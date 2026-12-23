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

#include <assert.h>
#include "platform/big_bss.h"
#include "platform/debug_log.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>

#ifdef _WIN32
  #include <direct.h>
  #include <sys/stat.h>
  #define CAVEX_MKDIR(path, mode) _mkdir(path)
  #define CAVEX_STAT _stat
  #define CAVEX_STAT_STRUCT struct _stat
  #define CAVEX_ISDIR(mode) (((mode) & _S_IFMT) == _S_IFDIR)

#else
  #include <sys/stat.h>
  #define CAVEX_MKDIR(path, mode) mkdir(path, mode)
  #define CAVEX_STAT stat
  #define CAVEX_STAT_STRUCT struct stat
  #define CAVEX_ISDIR(mode) S_ISDIR(mode)
#endif

#ifdef PLATFORM_PC
  #include "platform/pc/pc_input.h"
#endif

#ifdef PLATFORM_WII
	#include <fat.h>
	#include <gccore.h>
	#include <ogc/usb.h>
	#include <network.h>
	#include <unistd.h>
#endif

#ifdef PLATFORM_DS
  #include "platform/net_ds.h"
  #include <fat.h>
  #include <dvm.h>
  #include <unistd.h>
  #include <nds.h>
#endif

#include "item/recipe.h"
#include "particle.h"
#include "chunk_mesher.h"
#include "daytime.h"
#include "game/game_state.h"
#include "game/gui/screen.h"
#include "graphics/gfx_util.h"
#include "graphics/gui_util.h"
#include "graphics/gfx_settings.h"
#include "graphics/render_entity.h"
#include "item/recipe.h"
#include "network/client_interface.h"
#include "network/server_interface.h"
#include "network/server_local.h"
#include "network/net_client.h"
#include "network/lobby_client.h"
#include "network/net_tls.h"
#include "network/players.h"
#include "dedicated.h"
#include "particle.h"
#include "platform/gfx.h"
#include "platform/input.h"
#include "world.h"
#include "sound/sound.h"
#include "network/server_comunication.h"
#include "boot/boot.h"

#include "cNBT/nbt.h"
#include "cglm/cglm.h"
#include "lodepng/lodepng.h"
#include "game/skin.h"
#include "network/skin_table.h"

#if 1
  #define CAVEX_DEBUG_PRINTF(...) printf(__VA_ARGS__)
#else
  #define CAVEX_DEBUG_PRINTF(...) ((void)0)
#endif

#ifdef CAMERA_DEBUG
  #define CAMERA_DBG_PRINTF(...) CAVEX_DEBUG_PRINTF(__VA_ARGS__)
#else
  #define CAMERA_DBG_PRINTF(...) ((void)0)
#endif

#define LAVA_ALPHA 0xBB
#define WATER_ALPHA 0x80
#define PUMPKIN_BLUR_SIZE 64 /* misc/pumpkin.png edge length */


bool g_sdtrace = false;
volatile bool g_python_running = false;
volatile const char *g_cp = "init";
static char g_pictures_dir[256] = ".";
static char g_panorama_capture_dir[512];

static void make_dirs(const char* path) {
	char tmp[512];
	size_t n = strlen(path);
	if(n == 0 || n >= sizeof(tmp))
		return;
	memcpy(tmp, path, n + 1);

	for(char* p = tmp + 1; *p; p++) {
		if(*p == '/') {
			*p = '\0';
			CAVEX_MKDIR(tmp, 0755);
			*p = '/';
		}
	}
	CAVEX_MKDIR(tmp, 0755);
}

// todo: mv this functions
static void panorama_capture_apply_camera(struct camera* cam) {
	static const vec3 dirs[6] = {
		{ 0.0F,  0.0F, -1.0F},
		{ 1.0F,  0.0F,  0.0F},
		{ 0.0F,  0.0F,  1.0F},
		{-1.0F,  0.0F,  0.0F},
		{ 0.0F, -1.0F,  0.0F},
		{ 0.0F,  1.0F,  0.0F},
	};
	/* up vectors so every image lands on gutil_bg_panorama_cubemap()'s cube the
	 * right way: its bottom face (4) has the image top at -Z, its top face (5)
	 * at +Z; with the opposite vectors both came out turned by 180 degrees */
	static const vec3 ups[6] = {
		{0.0F, 1.0F,  0.0F},
		{0.0F, 1.0F,  0.0F},
		{0.0F, 1.0F,  0.0F},
		{0.0F, 1.0F,  0.0F},
		{0.0F, 0.0F, -1.0F},
		{0.0F, 0.0F,  1.0F},
	};

	int face = gstate.panorama_capture.face;
	if(face < 0 || face >= 6)
		return;

	vec3 eye = {cam->x, cam->y, cam->z};
	vec3 center = {cam->x + dirs[face][0],
				   cam->y + dirs[face][1],
				   cam->z + dirs[face][2]};

	glm_perspective(glm_rad(90.0F), 1.0F, 0.075F,
					gstate.config.render_distance, cam->projection);
	glm_lookat(eye, center, (float*)ups[face], cam->view);

	mat4 view_proj;
	glm_mat4_mul(cam->projection, cam->view, view_proj);
	glm_frustum_planes(view_proj, cam->frustum_planes);
}

static uint8_t lerp_u8(uint8_t a, uint8_t b, uint32_t t) {
	return (uint8_t)((a * (65536U - t) + b * t + 32768U) >> 16);
}

static void* resize_rgba(void* src_image, size_t src_w, size_t src_h,
						 size_t dst_w, size_t dst_h) {
	if(src_w == dst_w && src_h == dst_h)
		return src_image;

	uint8_t* src = src_image;
	uint8_t* dst = malloc(dst_w * dst_h * 4);
	if(!dst)
		return src_image;

	for(size_t y = 0; y < dst_h; y++) {
		uint32_t sy_fixed = dst_h > 1 ?
			(uint32_t)((uint64_t)y * (src_h - 1) * 65536U / (dst_h - 1)) : 0;
		size_t sy0 = sy_fixed >> 16;
		size_t sy1 = sy0 + 1 < src_h ? sy0 + 1 : sy0;
		uint32_t fy = sy_fixed & 0xFFFFU;

		for(size_t x = 0; x < dst_w; x++) {
			uint32_t sx_fixed = dst_w > 1 ?
				(uint32_t)((uint64_t)x * (src_w - 1) * 65536U / (dst_w - 1)) : 0;
			size_t sx0 = sx_fixed >> 16;
			size_t sx1 = sx0 + 1 < src_w ? sx0 + 1 : sx0;
			uint32_t fx = sx_fixed & 0xFFFFU;

			uint8_t* out = dst + (x + y * dst_w) * 4;
			uint8_t* p00 = src + (sx0 + sy0 * src_w) * 4;
			uint8_t* p10 = src + (sx1 + sy0 * src_w) * 4;
			uint8_t* p01 = src + (sx0 + sy1 * src_w) * 4;
			uint8_t* p11 = src + (sx1 + sy1 * src_w) * 4;

			for(int c = 0; c < 4; c++) {
				uint8_t top = lerp_u8(p00[c], p10[c], fx);
				uint8_t bot = lerp_u8(p01[c], p11[c], fx);
				out[c] = lerp_u8(top, bot, fy);
			}
		}
	}

	free(src_image);
	return dst;
}

static void panorama_capture_save_face(void) {
	int face = gstate.panorama_capture.face;
	if(face < 0 || face >= 6)
		return;

	size_t width, height;
	gfx_copy_world_framebuffer(NULL, &width, &height);

	void* image = malloc(width * height * 4);
	if(!image)
		return;

	gfx_copy_world_framebuffer(image, &width, &height);
	uint8_t* px = image;
	for(size_t i = 0; i < width * height; i++)
		px[i * 4 + 3] = 0xFF;

	bool resized_needed = width != 1024 || height != 1024;
	void* resized = resize_rgba(image, width, height, 1024, 1024);
	if(!resized_needed || resized != image) {
		image = resized;
		width = 1024;
		height = 1024;
	}

	char dir[512];
	if(face == 0 || !g_panorama_capture_dir[0]) {
		snprintf(g_panorama_capture_dir, sizeof(g_panorama_capture_dir),
				 "%s/%ld", g_pictures_dir, (long)time(NULL));
	}
	snprintf(dir, sizeof(dir), "%s", g_panorama_capture_dir);
	make_dirs(dir);

	char name[640];
	snprintf(name, sizeof(name), "%s/panorama_%d.png", dir, face);
	lodepng_encode32_file(name, image, width, height);

	free(image);

	gstate.panorama_capture.face++;
	if(gstate.panorama_capture.face >= 6)
		gstate.panorama_capture.active = false;
}

#ifdef PLATFORM_WII
static void *xfb2 = NULL;

/* libogc: registers the "soc:" device behind the POSIX socket functions
 * (socket/recv/poll/close, used by the multiplayer code). Only if_config()
 * calls it internally, net_init() does not -- and it has no public header. */
int socInit(void);

static void *net_thread(void *arg) {
    int ret = net_init();
    if (ret >= 0) {
        socInit();
        *((int*)arg) = 1;   // set net_ready
    }
    return NULL;
}

GXRModeObj* rmode3;
void* framebuffer3;
#endif

#ifdef PLATFORM_WII
  #ifdef NET_DEBUG
bool debugsendfirst = false;
  #endif
#endif

#ifdef SPLITSCREEN
static void splitscreen_viewport_rect(int player_index, int player_count,
									  int* out_x, int* out_y, int* out_w,
									  int* out_h) {
	int w = gfx_width();
	int h = gfx_height();

	// Top-left origin convention (matches the GUI screens and Wii GX). On PC the
	// gfx layer flips Y internally for OpenGL, so player 0 is always on top.
	if(player_count == 2) {
		int vp_h = h / 2;
		*out_x = 0;
		*out_w = w;
		*out_h = vp_h;
		*out_y = (player_index == 0) ? 0 : vp_h;
		return;
	}

	if(player_count == 4) {
		int vp_w = w / 2;
		int vp_h = h / 2;
		int row = player_index / 2; // 0..1 (top..bottom)
		int col = player_index % 2; // 0..1 (left..right)
		*out_w = vp_w;
		*out_h = vp_h;
		*out_x = col * vp_w;
		*out_y = row * vp_h;
		return;
	}

	// Fallback: vertical stack.
	int vp_h = h / player_count;
	*out_x = 0;
	*out_w = w;
	*out_h = vp_h;
	*out_y = player_index * vp_h;
}
#endif

#ifdef PLATFORM_PC // find out which path it is

int load_config(void) {
    char config_path[512];
    bool config_exists = false;

	#ifdef _WIN32
	const char* home = getenv("USERPROFILE");
	#else
	const char* home = getenv("HOME");
	#endif
    if(!home || !home[0]) {
        CAVEX_DEBUG_PRINTF("Failed to determine HOME for config.json\n");
        return 0;
    }

    snprintf(config_path, sizeof(config_path), "%s/.cavex/config_pc.json", home);

    {
        FILE* existing = fopen(config_path, "rb");
        if(existing) {
            config_exists = true;
            fclose(existing);
        }
    }

    // config laden
    if (!config_create(&gstate.config_user, config_path)) {
        CAVEX_DEBUG_PRINTF("Failed to load config: %s\n", config_path);
        return 0;
    }

    /* Die Frozen-Config enthaelt relative Entwicklungs-Pfade. Bei einer
       fehlenden PC-Konfiguration werden sie einmalig auf ~/.cavex umgesetzt,
       damit die installierte Version ohne kopierte JSON-Datei startet. */
    if(!config_exists) {
        JSON_Object* root = json_object(gstate.config_user.root);
        char path[512];
        snprintf(path, sizeof(path), "%s/.cavex/assets", home);
        json_object_dotset_string(root, "paths.texturepack", path);
        snprintf(path, sizeof(path), "%s/.cavex/saves", home);
        json_object_dotset_string(root, "paths.worlds", path);
        snprintf(path, sizeof(path), "%s/.cavex/bg", home);
        json_object_dotset_string(root, "paths.bg", path);
        snprintf(path, sizeof(path), "%s/.cavex/assets/sound", home);
        json_object_dotset_string(root, "paths.MP3", path);
        snprintf(path, sizeof(path), "%s/.cavex/assets/sound/sound", home);
        json_object_dotset_string(root, "paths.sounds", path);
        snprintf(path, sizeof(path), "%s/.cavex/tmp", home);
        json_object_dotset_string(root, "paths.tmp", path);
        snprintf(path, sizeof(path), "%s/.cavex/init.py", home);
        json_object_dotset_string(root, "paths.python_file", path);
        json_serialize_to_file_pretty(gstate.config_user.root, config_path);
    }

    return 1;
}

#endif

/* Von Python (gfx.reboot()) aufgerufen: markiert einen Neustart und beendet die
   Hauptschleife. Der Reboot-Check am Ende von main() ruft dann boot_dol(). */
void cavex_request_reboot(void) {
	gstate.reboot = true;
	gstate.quit = true;
}

static bool main_held_waterlily(void) {
	struct item_data held;
	return inventory_get_hotbar_item(
		windowc_get_latest(gstate_windows()[WINDOWC_INVENTORY]), &held)
		&& held.id == BLOCK_WATERLILY;
}

/* true while the active player wears a carved pumpkin as helmet */
static bool main_wearing_pumpkin(void) {
	struct item_data helmet;
	return gstate_windows()[WINDOWC_INVENTORY]
		&& inventory_get_slot(
			windowc_get_latest(gstate_windows()[WINDOWC_INVENTORY]),
			INVENTORY_SLOT_ARMOR, &helmet)
		&& helmet.id == BLOCK_PUMPKIN;
}

/* The view through the carved face, stretched over the player's view.
 * Drawn before the HUD so hotbar and crosshair stay on top. */
static void main_render_pumpkin_blur(int width, int height) {
	if(!main_wearing_pumpkin())
		return;
	gfx_bind_texture(&texture_pumpkin_blur);
	gutil_texquad_col(0, 0, 0, 0, PUMPKIN_BLUR_SIZE, PUMPKIN_BLUR_SIZE, width,
					  height, 0xFF, 0xFF, 0xFF, 0xFF);
}

#ifdef PLATFORM_WII
#ifndef USB_WAIT_MS
#define USB_WAIT_MS 2000
#endif

/* true, wenn s (ohne Beachtung der Gross-/Kleinschreibung) "usb:" enthaelt. */
static bool str_has_usb_prefix(const char* s) {
	for(; *s; s++) {
		if((s[0] | 0x20) == 'u' && (s[1] | 0x20) == 's' && (s[2] | 0x20) == 'b'
		   && s[3] == ':')
			return true;
	}
	return false;
}

static void usb_wait_for_storage(int argc, char** argv) {
#if USB_WAIT_MS > 0
	/* argv[0] gesetzt und nicht von USB gestartet -> nicht warten */
	if(argc >= 1 && argv && argv[0] && argv[0][0] && !str_has_usb_prefix(argv[0]))
		return;

	if(USB_Initialize() < 0)
		return;

	usb_device_entry dev[8];
	u8 cnt = 0;
	const struct timespec step = {0, 100 * 1000 * 1000}; /* 100 ms */
	for(int waited = 0; waited < USB_WAIT_MS; waited += 100) {
		cnt = 0;
		/* Interface-Klasse 0x08 = Mass Storage */
		if(USB_GetDeviceList(dev, 8, 0x08, &cnt) >= 0 && cnt > 0)
			break;
		nanosleep(&step, NULL);
	}
#else
	(void)argc;
	(void)argv;
#endif
}
#endif /* PLATFORM_WII */

static void hitch_start(ptime_t* time) {
	*time = time_get();
}

static void hitch_end(float* prof_tick_ms, ptime_t time_before) {
	const float hitch_tick_ms = time_diff_s(time_before, time_get()) * 1000.0f;
	*prof_tick_ms = *prof_tick_ms * 0.9f + hitch_tick_ms * 0.1f;
}





#ifdef PLATFORM_DS
#define BOOT_LOG(...) iprintf(__VA_ARGS__)
#else
#define BOOT_LOG(...) ((void)0)
#endif

// for MelonDS
#ifdef PLATFORM_DS
/* DSi SD card as a plain DISC_INTERFACE on top of calico's block devices.
 * A disc created from it has no known sector count, so libdvm trusts the
 * partition table instead of the capacity the card reports. */
static bool ds_sd_startup(void) {
	return blkDevInit(BlkDevice_TwlSdCard);
}

static bool ds_sd_inserted(void) {
	return blkDevIsPresent(BlkDevice_TwlSdCard);
}

static bool ds_sd_read(sec_t sector, sec_t count, void* buffer) {
	return blkDevReadSectors(BlkDevice_TwlSdCard, buffer, sector, count);
}

static bool ds_sd_write(sec_t sector, sec_t count, const void* buffer) {
	return blkDevWriteSectors(BlkDevice_TwlSdCard, buffer, sector, count);
}

static bool ds_sd_nop(void) {
	return true;
}

static const DISC_INTERFACE ds_sd_iface = {
	.ioType = 0x44534453, /* "SDSD" */
	.features = FEATURE_MEDIUM_CANREAD | FEATURE_MEDIUM_CANWRITE,
	.startup = ds_sd_startup,
	.isInserted = ds_sd_inserted,
	.readSectors = ds_sd_read,
	.writeSectors = ds_sd_write,
	.clearStatus = ds_sd_nop,
	.shutdown = ds_sd_nop,
};

/* fatInitDefault() rejects a partition that ends beyond the capacity the
 * card reports. melonDS always reports ~240 MiB (fixed CSD) while its
 * auto-sized SD images are larger, so "sd:" never gets mounted there. */
static bool ds_mount_sd_fallback(void) {
	if(!isDSiMode())
		return false;

	DvmDisc* raw = dvmDiscCreate(&ds_sd_iface);
	if(!raw)
		return false;

	/* also replaces the unknown sector count with the partition end */
	DvmPartInfo parts[4];
	unsigned count = dvmReadPartitionTable(raw, parts, 4, DVM_IDENT_FSTYPE);

	/* 8 pages of 8 sectors; 0 is rejected here (unlike in fatInit) */
	DvmDisc* disc = dvmDiscCacheCreate(raw, 8, 8);
	if(!disc) {
		raw->vt->destroy(raw);
		return false;
	}

	for(unsigned k = 0; k < count; k++) {
		if(parts[k].fstype && strcmp(parts[k].fstype, "vfat") == 0
		   && dvmMountVolume("sd", disc, parts[k].start_sector, "vfat"))
			return true;
	}

	disc->vt->destroy(disc);
	return false;
}
#endif

/////////////////////////////////////////////////
// MAIN()
/////////////////////////////////////////////////
/* write the user config as it is (players and the lobby keep their lists
 * in it) */
static void save_user_config(void) {
	if(gstate.config_user.root && gstate.config_user.filename[0])
		json_serialize_to_file_pretty(gstate.config_user.root,
									  gstate.config_user.filename);
}

#ifdef PLATFORM_DS
/* bottom screen frames in the last second (debug overlay) */
unsigned ds_gui_frames_per_s;
#endif

#ifdef PLATFORM_DS
/* Starts the bottom screen pass (draw) or its change check: the same state
 * before both, the hash covers the state the draw calls see. */
static void ds_gui_pass_begin(bool draw) {
	mat4 identity;
	glm_mat4_identity(identity);
	gfx_mode_gui();
	gfx_matrix_modelview(identity);
	gfx_ds_gui_hash_begin(draw);
	gutil_bg();
}
#endif

/* The 2D pass of the active screen (render2D, or the portal loading
 * screen). On the DS it goes to the bottom screen (ds_render_frame). */
static void render_2d_pass(void) {
	struct screen* active_screen = gstate.current_screen == &screen_ingame ?
		screen_get_player(0) :
		gstate.current_screen;
	if(gstate.portal_loading[0]) {
		/* Single-Player Portal-Ladescreen */
		int gw = gfx_width(), gh = gfx_height();
		gfx_mode_gui();
		gfx_blending(MODE_OFF);
		gfx_texture(false);
		gfx_alpha_test(false);
		gfx_draw_quads(
			4,
			(int16_t[]){0, 0, 0, gw, 0, 0, gw, gh, 0, 0, gh, 0},
			(uint8_t[]){0,0,0,255, 0,0,0,255, 0,0,0,255, 0,0,0,255},
			(uint16_t[]){0,0, 0,0, 0,0, 0,0});
		gfx_texture(true);
#ifdef SPLITSCREEN
		if(gstate.player_dims[0] == WORLD_DIM_OVERWORLD)
#else
		if(gstate.player_dims == WORLD_DIM_OVERWORLD)
#endif
			gutil_bg_block(TEXAT_NETHERRACK);
		else
			gutil_bg();
		gutil_text(gw / 2 - 100, gh / 2 - 8, "Loading World ...",
				   GFX_GUI_SCALE * 8, true);
	} else if(active_screen->render2D) {
		active_screen->render2D(active_screen, gfx_width(), gfx_height());
	}
}

int main(int argc, char **argv) 
{
#ifdef PLATFORM_DS
	/* Large buffers live in the extended DSi RAM (see platform/big_bss.h),
	 * which does not exist on the original DS. */
	if(!isDSiMode()) {
		consoleDemoInit();
		iprintf("CavEX2 requires a Nintendo DSi\n"
				"(or a 3DS in DSi mode).\n");
		while(1)
			swiWaitForVBlank();
	}

	/* No text console: the bottom screen shows the GUI (platform/ds/
	 * screens.c); fatal errors set one up (platform/debug_log.c). */
	/* show a crash screen with registers instead of freezing silently */
	defaultExceptionHandler();

	/* The DSi ARM9 can run at 134 MHz instead of the 67 MHz of the original
	 * DS, but only when requested. */
	bool fast_cpu = setCpuClock(true);
	iprintf("CPU: %s\n", fast_cpu ? "134 MHz" : "67 MHz (switch failed)");
	debug_log_idle_monitor_start(fast_cpu);
#endif
#ifdef PLATFORM_PC
	/* --help / --server <world> / --server --new <name> (dedicated.c) */
	struct cli_options cli;
	if(!cli_parse(argc, argv, &cli))
		return 2;
	if(cli.help) {
		cli_print_help(argc > 0 ? argv[0] : "cavex");
		return 0;
	}
#ifdef CAVEX_HEADLESS
	/* cavex_server can only run the dedicated server */
	if(!cli.server) {
		cli_print_help(argc > 0 ? argv[0] : "cavex_server");
		return 2;
	}
#endif
 #ifndef _WIN32
	signal(SIGPIPE, SIG_IGN);

	const char* home = getenv("HOME");
 #else
	const char* home = getenv("USERPROFILE");
 #endif
	if(home && home[0]) {
		/* Prefer an existing localized directory, otherwise use the usual
		 * English name and create it below. */
		char german_dir[sizeof(g_pictures_dir)];
		CAVEX_STAT_STRUCT st;
		snprintf(german_dir, sizeof(german_dir), "%s/Bilder", home);
		if(CAVEX_STAT(german_dir, &st) == 0 && CAVEX_ISDIR(st.st_mode))
			snprintf(g_pictures_dir, sizeof(g_pictures_dir), "%s", german_dir);
		else
			snprintf(g_pictures_dir, sizeof(g_pictures_dir), "%s/Pictures", home);
		make_dirs(g_pictures_dir);
	}
#endif


#ifdef PLATFORM_WII
	VIDEO_Init();

	rmode3 = VIDEO_GetPreferredMode(NULL);
    framebuffer3 = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode3));
#endif

	float daytime = 0.0f, tick_delta;
	bool render_world;

	gstate.quit   = false;
	gstate.reboot = false;

	gstate.camera = (struct camera) {
		.x = 0, .y = 0, .z = 0, .rx = 0, .ry = 0, .controller = {0, 0, 0}};
	gstate.config.fov = 70.0F;
	gstate.config.render_distance = 192.0F;
	gstate.config.fog_distance = 5 * 16.0F;
	gstate.world_loaded = false;
	gstate.held_item_animation.punch.start = time_get();
	gstate.held_item_animation.switch_item.start = time_get();
	gstate.digging.cooldown = time_get();
	gstate.digging.active = false;
	gstate.paused = false;
#ifdef SPLITSCREEN
	// Default to 2 players for splitscreen builds (can still be changed via menu).
	gstate.num_players = 2;
#else
	gstate.num_players = 1;
#endif
#ifdef SPLITSCREEN
	gstate.active_player = 0;
	for(int i = 0; i < 2; i++) {
		gstate.cameras[i] = gstate.camera;
		memset(&gstate.camera_hits[i], 0, sizeof(gstate.camera_hits[i]));
		gstate.local_players[i] = NULL;
		gstate.diggings[i] = gstate.digging;
		gstate.held_item_animations[i] = gstate.held_item_animation;
		gstate.in_water_arr[i] = false;
		gstate.player_screens[i] = &screen_ingame;
	}
#endif
#ifdef SPLITSCREEN
	for(int i = 2; i < 4; i++)
		gstate.player_screens[i] = &screen_ingame;
#else
	gstate.player_screens[0] = &screen_ingame;
#endif

	for(int i=1; i<4; i++) {
        gstate.player_sequence[i] = -1;
    }
    gstate.player_sequence[0] = 0; // default: chan 0

	rand_gen_seed(&gstate.rand_src);

#ifdef PLATFORM_WII
	usb_wait_for_storage(argc, argv);
	if (!fatInitDefault()) {
		VIDEO_Configure(rmode3);
		VIDEO_SetNextFramebuffer(xfb2);
		VIDEO_SetBlack(false);
		VIDEO_Flush();
		VIDEO_WaitVSync();
		if(rmode3->viTVMode & VI_NON_INTERLACE)
			VIDEO_WaitVSync();

		printf("fatInitDefault fails!");
		fflush(stdout);

		return 19;
	}
	/*#ifndef NDEBUG
		SYS_STDIO_Report(true);
		SYS_Report("[INIT] STDIO redirection is now active\n");
	#endif*/
	#if defined(CP_TRACE)
		thread_create(&g_cp_thread, cp_logger, NULL, 50);
	#endif

	if (!config_create(&gstate.config_user, "config_wii.json")) {
		CAVEX_DEBUG_PRINTF("Failed to load config.json\n");
	}
#endif
#ifdef PLATFORM_DS
	{
		bool fat_ok = fatInitDefault();
		char cwd[128];
		iprintf("FAT: %s\n", fat_ok ? "ok" : "FAILED");
		if(!fat_ok && ds_mount_sd_fallback())
			iprintf("SD: mounted via fallback\n");
		iprintf("argc=%d argv0=%s\n", argc,
				(argc > 0 && argv && argv[0]) ? argv[0] : "(none)");
		/* Loaders like Unlaunch pass no argv, so the working directory is the
		 * card root. Fall back to a list of common install directories. */
		static const char* const game_dirs[] = {
			".", "sd:/cavex", "sd:/apps/cavex", "sd:/cavex2",
			"sd:/apps/cavex2", "sd:/", "fat:/cavex", "fat:/apps/cavex",
			"fat:/cavex2", "fat:/apps/cavex2", "fat:/",
		};
		bool found = false;
		for(size_t k = 0; k < sizeof(game_dirs) / sizeof(*game_dirs); k++) {
			if(chdir(game_dirs[k]) != 0)
				continue;
			FILE* probe = fopen("assets/terrain.png", "rb");
			if(probe) {
				fclose(probe);
				found = true;
				break;
			}
		}
		iprintf("cwd: %s\n", getcwd(cwd, sizeof(cwd)) ? cwd : "(unknown)");
		iprintf("assets/terrain.png: %s\n", found ? "found" : "MISSING");
		if(!found) {
			/* keep the boot messages readable instead of scrolling them away
			 * and continuing with missing textures */
			debug_log_console_show();
			iprintf("Put the game in sd:/cavex/\n(with assets/). Press A.\n");
			while(1) {
				swiWaitForVBlank();
				scanKeys();
				if(keysDown() & KEY_A)
					break;
			}
			debug_log_console_hide();
		}
	}

	{
		unsigned free_kib, total_kib;
		debug_log_heap_free(&free_kib, &total_kib);
		DLOG("heap: %u of %u KiB free", free_kib, total_kib);
	}

	/* created from FROZEN_CONFIG_DS in the game directory if missing */
	if(!config_create(&gstate.config_user, "config_ds.json"))
		iprintf("config_ds.json: FAILED\n");
#endif
#ifdef PLATFORM_PC
	load_config();
#endif

	settings_init();
	/* the players of this console: local ones from the config, account
	 * players as the lobby sent them last */
	players_init(json_object(gstate.config_user.root), save_user_config,
				 lobby_client_accounts());

	/* TLS for the lobby and the relay: once, on the main thread, before any
	 * network thread or Python script uses mbedtls */
	if(!net_tls_init())
		printf("TLS unusable: %s\n", net_tls_last_error());

#ifdef PLATFORM_PC
	/* dedicated server: no window, graphics, sound or input */
	if(cli.server)
		return dedicated_run(&cli);
#endif

	/* first start: two local players to pick from */
	players_ensure_defaults();

#ifdef PLATFORM_DS
	iprintf("input_init...\n");
#endif
	input_init();
	blocks_init();
	items_init();
	render_entity_init();
	//render_monster_init();

	recipe_init();
#ifdef PLATFORM_DS
	iprintf("gfx_setup...\n");
#endif
	gfx_setup();
	
	BOOT_LOG("menu_screen_set...\n");
	menu_screen_set(&screen_mainmenu);

	BOOT_LOG("world_create ow...\n");
	world_create(&gstate.world);
	BOOT_LOG("world_create nether...\n");
	world_create(&gstate.world_nether);
	gstate.world_nether.dimension = WORLD_DIM_NETHER;
#ifdef SPLITSCREEN
	for(int _pi = 0; _pi < 4; _pi++)
		gstate.player_dims[_pi] = WORLD_DIM_OVERWORLD;
#endif

	gstate.windows = gstate.windows_by_player[0];
#ifdef SPLITSCREEN
	for(int p = 0; p < 4; p++)
		for(size_t k = 0; k < 256; k++)
			gstate.windows_by_player[p][k] = NULL;
#else
	for(size_t k = 0; k < 256; k++)
		gstate.windows_by_player[0][k] = NULL;
#endif

	skin_table_init();
	{
		char dir[256];
		snprintf(dir, sizeof(dir), "%s/skins",
				 config_read_string(&gstate.config_user, "paths.worlds",
									"saves"));
		skin_set_dir(dir);
	}
	BOOT_LOG("clin_init...\n");
	clin_init();
	BOOT_LOG("svin_init...\n");
	svin_init();
	BOOT_LOG("chunk_mesher_init...\n");
	chunk_mesher_init();
	BOOT_LOG("particle_init...\n");
	particle_init();

	BOOT_LOG("dict_entity_init...\n");
	dict_entity_init(gstate.entities);
	gstate.local_player = NULL;
	gstate.in_water = false;
	gstate.in_lava = false;

	/* server_local ist ~334 KB gross (u.a. die Fluid-Arrays fuer den
	 * Wasserfluss). Als lokale Variable waere das ein 334-KB-Stackframe in
	 * main() -- auf der Wii sprengt das mit dem MY=0-Custom-crt0 den kleineren
	 * Main-Stack und die App startet gar nicht erst. Es gibt nur diese eine
	 * Instanz und main() laeuft einmal, also statisch in den BSS legen. */
	static struct server_local server BIG_BSS;
	BOOT_LOG("server_local_create...\n");
	server_local_create(&server);
	/* host tuning from config_*.json; the server never reads gstate itself */
	svin_rpc_send(&(struct server_rpc) {
		.type = SRPC_SERVER_CONFIG,
		.payload.server_config.chunk_build_per_tick
			= gstate.settings.chunk_build_per_tick,
		.payload.server_config.chunk_build_budget_ms
			= gstate.settings.chunk_build_budget_ms,
	});
	BOOT_LOG("server_local_create ok\n");

	ptime_t last_frame = time_get();
	ptime_t last_tick = last_frame;
	
	#ifdef PLATFORM_WII
	xfb2 = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode3));

	console_init(xfb2,20,20,rmode3->fbWidth,rmode3->xfbHeight,rmode3->fbWidth*VI_DISPLAY_PIX_SZ);
	
    static volatile int net_ready = 0;
    lwp_t thread;
    LWP_CreateThread(
        &thread,
        net_thread,       // normale C-Funktion
		(void*)&net_ready, // Argument
        NULL,             // Stackbase (NULL für automatisch)
        0,                // Stackgröße (0 = default)
        50                // Priorität
    );
	#endif /*PLATFORM_WII*/

#ifdef PLATFORM_DS
	/* Wi-Fi in the background, with the console's stored access point.
	 * settings.ds_wifi = false leaves it off: melonDS does not emulate the
	 * DSi's Wi-Fi, its ARM7 crashed there and wrote into the emulated NAND
	 * (the DSi boot loader, the firmware no longer started). */
	if(json_object_dotget_boolean(json_object(gstate.config_user.root),
								  "settings.ds_wifi")
	   != 0) /* missing (-1) or true */
		net_ds_start(config_read_string(&gstate.config_user,
										"settings.ds_wifi_ssid", ""));
	iprintf("sound_init...\n");
#endif
	sound_init();

	{
		static enum mp3_sound bg_playlist[16] = {
			mp3_bg1, mp3_bg2, mp3_bg3,  mp3_bg4,  mp3_bg5,
			mp3_bg6, mp3_bg7, mp3_bg8,  mp3_bg1,  mp3_bg2,
			mp3_bg3, mp3_bg4, mp3_bg5,  mp3_bg6,  mp3_bg7,
			mp3_bg8,
		};
		/* The setting is loaded before sound_init().  Do not start the
		 * background playlist when the user disabled it in the config. */
		if(gstate.settings.bg_music_enabled)
			sound_play_bg(bg_playlist);
	}

#ifdef PLATFORM_PC
	pc_init();
#endif

	while(!gstate.quit) { // |-------------------| main loop |-------------------|
#ifdef PLATFORM_WII // network
	#ifdef NET_DEBUG
		if (gstate.network)
		{
			if (!debugsendfirst) {
				debug_init(192,168,15,152);
				debugsendfirst = true;
			}
		}
	#endif /*NET_DEBUG*/

		if (net_ready)
			gstate.network = true;
		else
			gstate.network = false;
#endif /*PLATFORM_WII*/
#ifdef PLATFORM_DS
		gstate.network = net_ds_ready();
#endif
#ifdef PLATFORM_PC
		//if conected //		TODO
		gstate.network = true;
#endif /*PLATFORM_PC*/



		ptime_t this_frame = time_get();
		gstate.stats.dt = time_diff_s(last_frame, this_frame);
		gstate.stats.fps = 1.0F / gstate.stats.dt;
		last_frame = this_frame;

		ptime_t _prof_tick0;
		float hitch_clin_ms = 0.0f;
		float hitch_tick_ms = 0.0f;
		float hitch_finish_ms = 0.0f;
		float hitch_render_ms = 0.0f;
		float hitch_gui_ms = 0.0f;
#ifdef PLATFORM_PC
		float hitch_world_prep_ms = 0.0f;
		float hitch_light_ms = 0.0f;
		float hitch_build_ms = 0.0f;
		float hitch_screen_ms = 0.0f;
		float hitch_flip_ms = 0.0f;
		float hitch_gui_screen_ms = 0.0f;
		float hitch_gui_split_ms = 0.0f;
		float hitch_gui_screenshot_ms = 0.0f;
		float hitch_gui_pc_update_ms = 0.0f;
		float hitch_sound_ms = 0.0f;
		float hitch_input_ms = 0.0f;
#endif


		if(gstate.paused) {
			gstate.world_time_start = time_add_ms(
				gstate.world_time_start, (int)(gstate.stats.dt * 1000.0F));
		}
		if(!gstate.paused)
			daytime
				= (float)(
					(
						gstate.world_time
						+ time_diff_ms(gstate.world_time_start, this_frame)
						/ DAY_TICK_MS
					)
						% DAY_LENGTH_TICKS
				) / (float)DAY_LENGTH_TICKS;

		if(!gstate.paused) daytime
			= (float)((gstate.world_time
					 + time_diff_ms(gstate.world_time_start, this_frame)
						 / DAY_TICK_MS)
						% DAY_LENGTH_TICKS)
			/ (float)DAY_LENGTH_TICKS;

			ptime_t _prof_t0 = time_get();
			lobby_client_update();


			// stop time befor clin_update() starts
			hitch_start(&_prof_tick0);

			clin_update();

			// stop time after clin_update() was started
			hitch_end(&gstate.stats.prof_clin_ms, _prof_tick0);


			/* lost the connection to a remote host -> back to the LAN list */
			if(net_client_state() == NETC_CLOSED) {
				char reason[96];
				snprintf(reason, sizeof(reason), "Disconnected: %s",
						 net_client_error());
				net_client_stop();
				gstate.world_loaded = false;
				gstate.paused = false;
				screen_network_worlds_message(reason);
				screen_set(&screen_network_worlds);
			}
			hitch_clin_ms = time_diff_s(_prof_t0, time_get()) * 1000.0f;
			gstate.stats.prof_clin_ms = gstate.stats.prof_clin_ms * 0.9f
				+ hitch_clin_ms * 0.1f;

#ifdef TEST_MULTIPLAYER_INPUT
#ifdef PLATFORM_PC
#ifdef SPLITSCREEN
			// Debug: verify splitscreen player pointers stay distinct and stable.
			static ptime_t last_lp_dbg;
			ptime_t now_lp_dbg = time_get();
			if(time_diff_ms(last_lp_dbg, now_lp_dbg) >= 1000) {
				struct entity* p0 = gstate.local_players[0];
				struct entity* p1 = gstate.local_players[1];
				CAVEX_DEBUG_PRINTF("[splitscreen] p0=%p id=%u pidx=%d | p1=%p id=%u pidx=%d | same_ptr=%d\n",
					   (void*)p0,
					   p0 ? (unsigned)p0->id : 0u,
					   p0 ? p0->data.local_player.player_index : -1,
					   (void*)p1,
					   p1 ? (unsigned)p1->id : 0u,
					   p1 ? p1->data.local_player.player_index : -1,
					   (p0 && p1 && p0 == p1) ? 1 : 0);
				last_lp_dbg = now_lp_dbg;
			}
#endif
#endif
#endif

			tick_delta = time_diff_s(last_tick, time_get()) / 0.05F;

		{
			ptime_t _prof_tick0;
			hitch_start(&_prof_tick0);

			while(tick_delta >= 1.0F) {
				last_tick = time_add_ms(last_tick, 50); // hitch
				tick_delta -= 1.0F;

				if(!gstate.paused) {
					particle_update();
					entities_client_tick(gstate.entities);
				}
			}
			hitch_end(&gstate.stats.prof_tick_ms, _prof_tick0);
		}

		render_world
			= gstate.current_screen->render_world && gstate.world_loaded;

#ifdef SPLITSCREEN
		if(splitscreen_enabled() && render_world) {
			int player_count = splitscreen_player_count();
			for(int p = 0; p < player_count; p++) {
				splitscreen_load_player(p);
				struct world* upw = gstate_player_world(p); /* Spieler-Welt für Update */
				#ifdef CAMERA_DEBUG
				// Debug: verify that camera rotation persists across frames and
				// doesn't get reset somewhere else.
				static ptime_t last_cam_dbg;
				ptime_t now_dbg = time_get();
				bool do_dbg = (p == 0) && (time_diff_ms(last_cam_dbg, now_dbg) >= 250);
				float rx_pre = gstate.camera.rx;
				float ry_pre = gstate.camera.ry;
				#endif
				if(gstate.local_player)
					camera_attach(&gstate.camera, gstate.local_player,
								  tick_delta, gstate.stats.dt);
				#ifdef CAMERA_DEBUG
				if(do_dbg) {
					CAMERA_DBG_PRINTF("[main ss p0] cam pre=(%.2f %.2f) post=(%.2f %.2f) stored_before=(%.2f %.2f)\n",
						   glm_deg(rx_pre), glm_deg(ry_pre),
						   glm_deg(gstate.camera.rx), glm_deg(gstate.camera.ry),
						   glm_deg(gstate.cameras[0].rx), glm_deg(gstate.cameras[0].ry));
				}
				#endif

				bool in_water_new = false;
				bool in_lava_new = false;
				struct block_data blk = world_get_block(
					upw, floorf(gstate.camera.x),
					floorf(gstate.camera.y + 0.1F),
					floorf(gstate.camera.z));

					in_water_new = blk.type == BLOCK_WATER_FLOW
												|| blk.type == BLOCK_WATER_STILL;
					in_lava_new = blk.type == BLOCK_LAVA_FLOW
												|| blk.type == BLOCK_LAVA_STILL;

			#ifndef GFX_FANCY_LIQUIDS
				if(gstate.in_water != in_water_new) {
			#endif
					gstate.in_water = in_water_new;
			#ifndef GFX_FANCY_LIQUIDS
					world_redraw_chunks(upw);
				}
				if (gstate.in_lava != in_lava_new) {
			#endif
					gstate.in_lava = in_lava_new;
			#ifndef GFX_FANCY_LIQUIDS
					world_redraw_chunks(upw);
				}
			#endif

				{
					vec3 origin, dir;
					camera_get_ray(&gstate.camera, origin, dir);

					float tHit;
						struct entity *hitE = raycast_entity(&gstate.entities,
															 origin, dir,
															 gstate.local_player,
															 4.5f,
															 &tHit);
						if(hitE && hitE->type == ENTITY_ITEM)
							hitE = NULL;
						/* Spieler in anderer Dimension nicht treffbar */
						if(hitE && hitE->type == ENTITY_LOCAL_PLAYER
						   && gstate.player_dims[hitE->data.local_player.player_index]
						      != gstate.player_dims[p])
							hitE = NULL;

						if(hitE) {
							gstate.camera_hit.entity_hit = true;
							gstate.camera_hit.entity_id  = hitE->id;
							gstate.camera_hit.hit = false;
					} else {
						gstate.camera_hit.entity_hit = false;
						gstate.camera_hit.entity_id  = 0;

						camera_ray_pick(upw,
										gstate.camera.x, gstate.camera.y,
										gstate.camera.z,
										gstate.camera.x
											+ sinf(gstate.camera.rx)
											  * sinf(gstate.camera.ry) * 4.5F,
										gstate.camera.y
											+ cosf(gstate.camera.ry) * 4.5F,
										gstate.camera.z
											+ cosf(gstate.camera.rx)
											  * sinf(gstate.camera.ry) * 4.5F,
										&gstate.camera_hit,
										main_held_waterlily());
					}
				}

				splitscreen_store_player(p);
				#ifdef CAMERA_DEBUG
				if(do_dbg) {
					CAMERA_DBG_PRINTF("[main ss p0] stored_after=(%.2f %.2f)\n",
						   glm_deg(gstate.cameras[0].rx), glm_deg(gstate.cameras[0].ry));
					last_cam_dbg = now_dbg;
				}
				#endif
			}
			splitscreen_load_player(0);
		} else {
#endif
			{
			struct world* upw = gstate_player_world(0);
			if(gstate.local_player)
				camera_attach(&gstate.camera, gstate.local_player, tick_delta,
								gstate.stats.dt);
			// update particle‐system with current camera pos for spawn‐culling
			particle_set_camera((vec3){
			    gstate.camera.x,
			    gstate.camera.y,
			    gstate.camera.z
			});

			bool in_water_new = false;
			bool in_lava_new = false;

			if(render_world) {
				struct block_data blk = world_get_block(
					upw, floorf(gstate.camera.x),
					floorf(gstate.camera.y + 0.1F), floorf(gstate.camera.z));

				in_water_new = blk.type == BLOCK_WATER_FLOW || blk.type == BLOCK_WATER_STILL;
				in_lava_new = blk.type == BLOCK_LAVA_FLOW || blk.type == BLOCK_LAVA_STILL;

			#ifndef GFX_FANCY_LIQUIDS
				if(gstate.in_water != in_water_new) {
			#endif
					gstate.in_water = in_water_new;	
			#ifndef GFX_FANCY_LIQUIDS
					world_redraw_chunks(upw);
				}

				if (gstate.in_lava != in_lava_new) {
			#endif
					gstate.in_lava = in_lava_new;
			#ifndef GFX_FANCY_LIQUIDS
					world_redraw_chunks(upw);
				}
			#endif
			}

			camera_update(&gstate.camera, gstate.in_water || gstate.in_lava);
			if(gstate.panorama_capture.active)
				panorama_capture_apply_camera(&gstate.camera);

			if(render_world) {
				/* world_pre_render wird jetzt erst im Render-Pfad aufgerufen,
				 * damit world_pre_render_clear() vor world_build_chunks() sicher
				 * alle Welten leeren kann. */
				{
					// 1) Bereken eerst de ray‐origin en direction uit de camera
					vec3 origin, dir;
					camera_get_ray(&gstate.camera, origin, dir);

					// 2) Probeer eerst een entiteit te raken binnen 4.5 eenheid
					float tHit;
						struct entity *hitE = raycast_entity(&gstate.entities,
															 origin, dir,
															 gstate.local_player,
															 4.5f,
															 &tHit);
						if(hitE && hitE->type == ENTITY_ITEM)
							hitE = NULL;
						/* Spieler in anderer Dimension nicht treffbar */
#ifdef SPLITSCREEN
						if(hitE && hitE->type == ENTITY_LOCAL_PLAYER
						   && gstate.player_dims[hitE->data.local_player.player_index]
						      != gstate.player_dims[gstate_active_player()])
							hitE = NULL;
#endif

						if (hitE) {
							gstate.camera_hit.entity_hit = true;
							gstate.camera_hit.entity_id  = hitE->id;
							gstate.camera_hit.hit = false;
					}
					else {
						gstate.camera_hit.entity_hit = false;
						gstate.camera_hit.entity_id  = 0;

						camera_ray_pick(upw,
										gstate.camera.x, gstate.camera.y, gstate.camera.z,
										gstate.camera.x + sinf(gstate.camera.rx) * sinf(gstate.camera.ry) * 4.5F,
										gstate.camera.y +            cosf(gstate.camera.ry) * 4.5F,
										gstate.camera.z + cosf(gstate.camera.rx) * sinf(gstate.camera.ry) * 4.5F,
										&gstate.camera_hit,
										main_held_waterlily());
					}
				}
			} else {
			    world_pre_render_clear(upw);
			    gstate.camera_hit.hit        = false;
			    gstate.camera_hit.entity_hit = false;
			    gstate.camera_hit.entity_id  = 0;
			}
			} /* upw block */
#ifdef SPLITSCREEN
		}
#endif

#ifdef SPLITSCREEN
		/* Nether-Welt nur verarbeiten wenn ein Spieler darin ist */
		bool _has_nether = false;
		for(int _np = 0; _np < splitscreen_player_count(); _np++)
			if(gstate.player_dims[_np] == WORLD_DIM_NETHER) { _has_nether = true; break; }
#else
		bool _has_nether = false;
#endif
		/* render-ilist ALLER Welten leeren bevor world_build_chunks iteriert:
		 * world_pre_render wird erst im Render-Loop aufgerufen. Bis dahin kann
		 * die ilist Zeiger auf freigegene Chunks enthalten (z.B. nach retire
		 * wenn kein Spieler mehr in dieser Dimension ist). */
	#ifdef PLATFORM_PC
		ptime_t _prof_world_prep0 = time_get();
	#endif

		world_pre_render_clear(&gstate.world);

	#ifdef PLATFORM_PC
		ptime_t _prof_light0 = time_get();
	#endif

		world_update_lighting(&gstate.world);

	#ifdef PLATFORM_PC
		hitch_light_ms += time_diff_s(_prof_light0, time_get()) * 1000.0f;
		ptime_t _prof_build0 = time_get();
	#endif

		world_build_chunks(&gstate.world, CHUNK_MESHER_QLENGTH);

	#ifdef PLATFORM_PC
		hitch_build_ms += time_diff_s(_prof_build0, time_get()) * 1000.0f;
	#endif

		if(_has_nether) {
			world_pre_render_clear(&gstate.world_nether);

	#ifdef PLATFORM_PC
			_prof_light0 = time_get();
	#endif

			world_update_lighting(&gstate.world_nether);

	#ifdef PLATFORM_PC
			hitch_light_ms += time_diff_s(_prof_light0, time_get()) * 1000.0f;
			_prof_build0 = time_get();
	#endif

			world_build_chunks(&gstate.world_nether, CHUNK_MESHER_QLENGTH);

	#ifdef PLATFORM_PC
			hitch_build_ms += time_diff_s(_prof_build0, time_get()) * 1000.0f;
	#endif

		}

	#ifdef PLATFORM_PC
		hitch_world_prep_ms = time_diff_s(_prof_world_prep0, time_get()) * 1000.0f;
	#endif

	#ifdef PLATFORM_PC
		ptime_t _prof_screen0 = time_get();
	#endif

#ifdef CAVEX_DS_AUTOTEST
		{ /* test builds only: straight into a new world, one player */
			static bool autotest_started = false;
			static int autotest_frames = 0;
			if(!autotest_started && ++autotest_frames > 30) {
				autotest_started = true;
				gstate.num_players = 1;
				gstate.player_sequence[0] = 0;
#if CAVEX_DS_AUTOTEST == 2
				DLOG("autotest: load Glacier");
				struct server_rpc rpc = {0};
				rpc.type = SRPC_LOAD_WORLD;
				string_init_set_str(rpc.payload.load_world.name,
									"saves/Glacier");
				svin_rpc_send(&rpc);
				screen_set(&screen_load_world);
#else
				DLOG("autotest: new world");
				screen_new_world_autotest();
#endif
			}
			/* chunks still waiting for the mesher, every 3 s */
			static ptime_t autotest_last;
			if(time_diff_ms(autotest_last, time_get()) >= 3000) {
				autotest_last = time_get();
				DLOG("autotest: dirty %u",
					 (unsigned)world_count_dirty_chunks(&gstate.world));
			}
		}
#endif
		if(gstate.current_screen->update)
			gstate.current_screen->update(gstate.current_screen,
											gstate.stats.dt);

	#ifdef PLATFORM_PC
		hitch_screen_ms = time_diff_s(_prof_screen0, time_get()) * 1000.0f;
	#endif

		cdbg_flush(); /* Debug-Nachrichten vom Server-Thread senden */

		render_world
			= gstate.current_screen->render_world && gstate.world_loaded;

		/* Nebel an die (dynamische) Sichtweite koppeln: schrumpft vd, wird der
		 * Nebel dichter genau an der Chunk-Grenze; waechst vd, zieht er wieder
		 * auf. So werden am Rand nachladende/entladene Chunks vom Nebel verdeckt
		 * statt sichtbar zu poppen. fog_distance = vd * 16 (= vd Chunks) ist das
		 * urspruengliche Verhaeltnis, nur jetzt dynamisch. Sanftes Nachziehen,
		 * damit vd-Wechsel (Governor) nicht springen. Skybox/Wolken skalieren in
		 * gfx_util bereits mit fog_distance -> folgen automatisch mit. */
		if(render_world) {
			float target = (float)g_effective_view_distance * 16.0F;
			float k = gstate.stats.dt * 6.0F;
			if(k > 1.0F || k < 0.0F)
				k = 1.0F;
			gstate.config.fog_distance
				+= (target - gstate.config.fog_distance) * k;
		}

	#ifdef PLATFORM_PC
		ptime_t _prof_flip0 = time_get();
	#endif

		gfx_flip_buffers(&gstate.stats.dt_gpu, &gstate.stats.dt_vsync);

	#ifdef PLATFORM_PC
		hitch_flip_ms = time_diff_s(_prof_flip0, time_get()) * 1000.0f;
	#endif

		/* camera movement since the last rendered frame decides whether the
		 * render pass may be skipped (DS only, see GFX_SKIP_FRAME) */
		static float last_cam[5];
		float cam[5] = {gstate.camera.x, gstate.camera.y, gstate.camera.z,
						gstate.camera.rx, gstate.camera.ry};
		bool cam_changed = memcmp(cam, last_cam, sizeof(cam)) != 0;
		memcpy(last_cam, cam, sizeof(cam));
#ifdef PLATFORM_DS
		/* a moving entity in view is a change of the scene, too: with only
		 * the camera checked, another player walking past was not drawn
		 * until he stopped or the own player moved */
		{
			static uint32_t last_entity_sum;
			uint32_t sum = 0;
			dict_entity_it_t it;
			dict_entity_it(it, gstate.entities);
			while(!dict_entity_end_p(it)) {
				struct entity* e = dict_entity_ref(it)->value;
				dict_entity_next(it);
				if(!e || e == gstate.local_player)
					continue;
				float dx = e->pos[0] - gstate.camera.x;
				float dz = e->pos[2] - gstate.camera.z;
				if(dx * dx + dz * dz > 48.0F * 48.0F)
					continue;
				/* 1/64 block steps are enough to see */
				sum = sum * 31u + (uint32_t)(int32_t)(e->pos[0] * 64.0F);
				sum = sum * 31u + (uint32_t)(int32_t)(e->pos[1] * 64.0F);
				sum = sum * 31u + (uint32_t)(int32_t)(e->pos[2] * 64.0F);
			}
			if(sum != last_entity_sum) {
				last_entity_sum = sum;
				cam_changed = true;
			}
		}
		/* Both screens (platform/ds/screens.c): a frame is drawn either for
		 * the top screen (world, render3D) or, when the 2D pass changed, for
		 * the bottom screen (render2D). With the world in view (ingame) two
		 * bottom frames never follow each other. */
		static bool ds_gui_dirty = true, ds_last_gui = false;
		static uint32_t ds_gui_shown_hash;
		/* the debug overlay and the free memory display are not part of the
		 * change check (gfx_ds_gui_hash_pause), and a texture can change
		 * without a change of the draw calls: refresh once a second */
		static ptime_t ds_gui_time;
		if(time_diff_ms(ds_gui_time, time_get()) >= 1000)
			ds_gui_dirty = true;
		extern unsigned tex_ds_uploads;
		static unsigned ds_uploads_seen;
		if(tex_ds_uploads != ds_uploads_seen) {
			ds_uploads_seen = tex_ds_uploads;
			ds_gui_dirty = true;
		}
		bool ds_gui_frame = ds_gui_dirty
			&& !(ds_last_gui && gstate.current_screen == &screen_ingame);
		static ptime_t ds_gui_count_time;
		static unsigned ds_gui_count;
		if(ds_gui_frame) {
			ds_gui_time = time_get();
			ds_gui_count++;
		}
		if(time_diff_ms(ds_gui_count_time, time_get()) >= 1000) {
			ds_gui_frames_per_s = ds_gui_count;
			ds_gui_count = 0;
			ds_gui_count_time = time_get();
		}
		ds_last_gui = ds_gui_frame;
		gfx_ds_screens_frame(ds_gui_frame);
		bool skip_render = GFX_SKIP_FRAME(cam_changed || ds_gui_frame);
#else
		bool skip_render = GFX_SKIP_FRAME(cam_changed);
#endif

		ptime_t _prof_render0 = time_get();
		bool rendered_2d = false;
#ifdef PLATFORM_DS
		if(ds_gui_frame) {
			/* no gfx_clear_buffers: gutil_bg covers the whole screen, and a
			 * clear color of its own reached the first refresh of the next
			 * world frame (a black sky) */
			ds_gui_pass_begin(true);
			render_2d_pass();
			ds_gui_shown_hash = gfx_ds_gui_hash_end();
			ds_gui_dirty = false;
			rendered_2d = true;
		} else
#endif
		if(!gstate.paused && !skip_render) {
			// must not modify displaylists while still rendering!
			chunk_mesher_receive();
			/* Retire the previous frame's rendered chunks (GPU is done with
			 * them). Each player's current set is adopted AFTER its world_render
			 * below -- see world_render_adopt. Splitting retire/adopt fixes a
			 * per-frame reference leak in split-screen: previously only the last
			 * player's render set was adopted, so every other player's visible
			 * chunks leaked a ref each frame and could never be freed. */
			world_render_retire(&gstate.world);
			/* Nether retire nur wenn letzten Frame ein adopt stattfand */
			static bool s_nether_adopted = false;
			if(s_nether_adopted) {
				world_render_retire(&gstate.world_nether);
				/* render-ilist sofort leeren: retire befreit die Chunks via
				 * chunk_unref, aber die Zeiger in world_nether.render bleiben
				 * sonst stehen (dangling). Nächstes world_build_chunks würde
				 * die ilist iterieren und die Assertion auslösen. */
				world_pre_render_clear(&gstate.world_nether);
				s_nether_adopted = false;
			}

			vec3 top_plane_color, bottom_plane_color, atmosphere_color;
			/* Vorberechnung für non-splitscreen; in SPLITSCREEN wird
			 * daytime_sky_colors pro Spieler neu berechnet. */
			daytime_sky_colors(daytime, top_plane_color, bottom_plane_color,
								 atmosphere_color);

#ifdef SPLITSCREEN
			if(splitscreen_enabled() && render_world) {
				int player_count = splitscreen_player_count();
				for(int p = 0; p < player_count; p++) {
					int vp_x, vp_y, vp_w, vp_h;
					int gui_w, gui_h;
#ifdef PLATFORM_PC
					/* enter the 3D pass first so gfx_width()/gfx_height() report
					 * the native resolution for the viewport math below */
					gfx_mode_world();
#endif
					splitscreen_viewport_rect(p, player_count, &vp_x, &vp_y,
											  &vp_w, &vp_h);
					splitscreen_load_player(p);

					/* Portal-Ladescreen: 3D komplett überspringen. */
					if(gstate.portal_loading[p]) {
						int _vx, _vy, _vw, _vh;
						splitscreen_viewport_rect(p, player_count, &_vx, &_vy, &_vw, &_vh);
						gfx_viewport(_vx, _vy, _vw, _vh);
						gfx_scissor(true, _vx, _vy, _vw, _vh);
						gfx_mode_gui_viewport(_vw, _vh);
						gfx_blending(MODE_OFF);
						gfx_texture(false);
						gfx_alpha_test(false);
						gfx_draw_quads(4,
							(int16_t[]){0,0,0, _vw,0,0, _vw,_vh,0, 0,_vh,0},
							(uint8_t[]){0,0,0,255, 0,0,0,255, 0,0,0,255, 0,0,0,255},
							(uint16_t[]){0,0, 0,0, 0,0, 0,0});
						gfx_texture(true);
						if(gstate.player_dims[p] == WORLD_DIM_OVERWORLD)
							gutil_bg_block(TEXAT_NETHERRACK);
						else
							gutil_bg();
						gutil_text(_vw / 2 - 100, _vh / 2 - 8,
						           "Loading World ...",
						           GFX_GUI_SCALE * 8, true);
						gfx_scissor(false, 0, 0, 0, 0);
						splitscreen_store_player(p);
						continue;
					}

					struct world* pw = gstate_player_world(p);
					/* Himmelsfarben pro Spieler basierend auf seiner Dimension */
					daytime_render_dim = pw->dimension;
					daytime_sky_colors(daytime, top_plane_color, bottom_plane_color,
									   atmosphere_color);
					struct screen* active_screen
						= gstate.current_screen == &screen_ingame ?
							  screen_get_player(p) :
							  gstate.current_screen;

					/* Render the SAME projection as single-player and just crop
					 * to the player's strip (cover + scissor), so the world is
					 * not squished/stretched. The 3D viewport covers the strip at
					 * the full-screen aspect; the scissor clips it to the strip
					 * (e.g. 2-player = single-player view cut off top/bottom).
					 * The centering gives a negative origin for the top player;
					 * gfx_viewport takes signed coords, so this works on both PC
					 * (GL) and Wii (GX) -- the scissor below does the cropping. */
					/* Cover-Viewport-Koordinaten berechnen und speichern
					 * (werden unten für den Wii-Hintergrund-Quad wiederverwendet). */
					int cvp_fw = gfx_width(), cvp_fh = gfx_height();
					float cvp_cover = fmaxf((float)vp_w / cvp_fw,
					                        (float)vp_h / cvp_fh);
					int cvp_pw = (int)roundf(cvp_fw * cvp_cover);
					int cvp_ph = (int)roundf(cvp_fh * cvp_cover);
					int cvp_ox = vp_x + vp_w / 2 - cvp_pw / 2;
					int cvp_oy = vp_y + vp_h / 2 - cvp_ph / 2;
					gfx_viewport(cvp_ox, cvp_oy, cvp_pw, cvp_ph);
					gfx_scissor(true, vp_x, vp_y, vp_w, vp_h);

					if(gstate.panorama_capture.active)
						gfx_begin_panorama_capture(1024);

					if(render_world) {
						gfx_clear_buffers(atmosphere_color[0], atmosphere_color[1],
											atmosphere_color[2]);
					} else {
						gfx_clear_buffers(128, 128, 128);
					}

						gfx_fog_color(atmosphere_color[0], atmosphere_color[1],
										atmosphere_color[2]);

						// Use the single-player (full-screen) aspect so the view
						// is identical to single-player; the strip just crops it
						// (see the cover+scissor viewport above).
						camera_update_viewport(&gstate.camera, gstate.in_water || gstate.in_lava,
											   (float)gfx_width()
												   / (float)gfx_height());
						world_pre_render(pw, &gstate.camera,
										 gstate.camera.view);

					gfx_mode_world();
					gfx_matrix_projection(gstate.camera.projection, true);

					if(render_world) {
						gfx_update_light(daytime_brightness(daytime),
										 world_dimension_light(pw));

#ifdef PLATFORM_WII
						/* Wii: GX_SetCopyClear ist global und löscht beim
						 * Frame-Ende das gesamte EFB mit der letzten gesetzten
						 * Farbe (= Spieler 2). Daher füllen wir den Hintergrund
						 * für jeden Spieler explizit mit einem 2D-Quad. */
						{
							uint8_t _br = (uint8_t)atmosphere_color[0];
							uint8_t _bg = (uint8_t)atmosphere_color[1];
							uint8_t _bb = (uint8_t)atmosphere_color[2];
							gfx_viewport(vp_x, vp_y, vp_w, vp_h);
							gfx_mode_gui_viewport(vp_w, vp_h);
							gfx_texture(false);
							gfx_blending(MODE_OFF);
							gfx_alpha_test(false);
							gfx_draw_quads(4,
								(int16_t[]){0,0,0, vp_w,0,0,
								            vp_w,vp_h,0, 0,vp_h,0},
								(uint8_t[]){_br,_bg,_bb,0xFF,
								            _br,_bg,_bb,0xFF,
								            _br,_bg,_bb,0xFF,
								            _br,_bg,_bb,0xFF},
								(uint16_t[]){0,0, 0,0, 0,0, 0,0});
							gfx_viewport(cvp_ox, cvp_oy, cvp_pw, cvp_ph);
							gfx_scissor(true, vp_x, vp_y, vp_w, vp_h);
							gfx_mode_world();
							gfx_matrix_projection(gstate.camera.projection, true);
						}
#endif

					/* Sky-Box immer rendern: scissor-aware Quads setzen den
					 * Hintergrund korrekt pro Spieler-Viewport. Im Nether
					 * sind die Farben dunkelrot; Sonne/Sterne werden vom
					 * Bedrock-Deckel und dem Nether-Nebel verdeckt. */
					gutil_sky_box(gstate.camera.view,
									daytime_celestial_angle(daytime),
									atmosphere_color,
									top_plane_color, bottom_plane_color);

					gstate.stats.chunks_rendered
						= world_render(pw, &gstate.camera, false);
					} else {
						gstate.stats.chunks_rendered = 0;
					}

					if(active_screen->render3D) {
						gfx_fog(false);
						active_screen->render3D(active_screen, gstate.camera.view);
					}

					if(render_world) {
						gfx_fog(false);
						particle_set_camera((vec3){
						    gstate.camera.x,
						    gstate.camera.y,
						    gstate.camera.z
						});
						particle_render(
							gstate.camera.view,
							(vec3) {gstate.camera.x, gstate.camera.y,
									gstate.camera.z},
							tick_delta);
						entities_client_render(gstate.entities, &gstate.camera,
											   pw, tick_delta);
						gfx_fog(true);

						#ifdef GFX_FANCY_LIQUIDS
						world_render(pw, &gstate.camera, true);
						#endif

						#ifdef GFX_CLOUDS
						if(pw->dimension == WORLD_DIM_OVERWORLD)
							gutil_clouds(gstate.camera.view,
							daytime_brightness(daytime));
						#endif
					}

#ifdef PLATFORM_PC
					/* The GUI is drawn into a separate fixed-resolution buffer.
					 * Switch to the GUI pass first (so gfx_width()/gfx_height()
					 * report the logical resolution), then recompute this
					 * player's viewport in that logical space. */
					gfx_mode_gui();
					int gvp_x, gvp_y, gvp_w, gvp_h;
					splitscreen_viewport_rect(p, player_count, &gvp_x, &gvp_y,
											  &gvp_w, &gvp_h);
					gfx_viewport(gvp_x, gvp_y, gvp_w, gvp_h);
					gfx_scissor(true, gvp_x, gvp_y, gvp_w, gvp_h);

					gui_w = gvp_w;
					gui_h = gvp_h;
					if(active_screen != &screen_ingame)
						screen_viewport_size(p, &gui_w, &gui_h);

					gfx_mode_gui_viewport(gui_w, gui_h);
#else
					/* The HUD/2D fills the player's strip in its own coordinate
					 * space -- reset from the oversized 3D cover viewport back to
					 * the plain strip so it isn't shifted/scaled. */
					gfx_viewport(vp_x, vp_y, vp_w, vp_h);
					gfx_scissor(true, vp_x, vp_y, vp_w, vp_h);

					gui_w = vp_w;
					gui_h = vp_h;
					if(active_screen != &screen_ingame)
						screen_viewport_size(p, &gui_w, &gui_h);

					gfx_mode_gui_viewport(gui_w, gui_h);
#endif

					/* in_water/in_lava are only updated while a world is drawn: in a menu
					 * after leaving the world they still hold the last state */
					if(render_world && gstate.in_water) {
						gfx_bind_texture(&texture_water);
						gutil_texquad_col(0, 0,
											-gstate.camera.rx / GLM_PI * 256,
											gstate.camera.ry / GLM_PI * 256, 512,
											512 * (float)vp_h / (float)vp_w,
											vp_w, vp_h, 0xFF, 0xFF, 0xFF,
											WATER_ALPHA);
					} else if(render_world && gstate.in_lava) {
						gfx_bind_texture(&texture_lava);
						gutil_texquad_col(0, 0,
											-gstate.camera.rx / GLM_PI * 256,
											gstate.camera.ry / GLM_PI * 256, 512,
											512 * (float)vp_h / (float)vp_w,
											vp_w, vp_h, 0xFF, 0xFF, 0xFF,
											LAVA_ALPHA);
					}
					if(render_world)
						main_render_pumpkin_blur(vp_w, vp_h);

					if(active_screen->render2D)
						active_screen->render2D(active_screen, gui_w, gui_h);

					/* Adopt this player's rendered set (both world_render passes
					 * above used it) so its reference survives to next frame's
					 * retire. Must run once per world_pre_render / per player. */
					if(render_world) {
						world_render_adopt(pw);
						if(pw == &gstate.world_nether)
							s_nether_adopted = true;
					}

					splitscreen_store_player(p);
				}

				gfx_scissor(false, 0, 0, 0, 0);
				rendered_2d = true;
			} else {
#endif
				{
				/* Einzel-Spieler: aktuelle Spieler-Welt bestimmen */
				struct world* spw = gstate_player_world(0);
				daytime_render_dim = spw->dimension;
				daytime_sky_colors(daytime, top_plane_color, bottom_plane_color,
								   atmosphere_color);

				if(render_world) {
					gfx_clear_buffers(atmosphere_color[0], atmosphere_color[1],
										atmosphere_color[2]);
				} else {
					gfx_clear_buffers(128, 128, 128);
				}

					gfx_fog_color(atmosphere_color[0], atmosphere_color[1],
									atmosphere_color[2]);

					gfx_mode_world();
					if(gstate.panorama_capture.active) {
						int size = gfx_width() < gfx_height() ? gfx_width() : gfx_height();
						gfx_viewport((gfx_width() - size) / 2,
									 (gfx_height() - size) / 2, size, size);
					}
					gfx_matrix_projection(gstate.camera.projection, true);

				if(render_world) {
					world_pre_render(spw, &gstate.camera, gstate.camera.view);

					gfx_update_light(daytime_brightness(daytime),
									 world_dimension_light(spw));

					gutil_sky_box(gstate.camera.view,
									daytime_celestial_angle(daytime),
									atmosphere_color,
									top_plane_color, bottom_plane_color);

					gstate.stats.chunks_rendered
						= world_render(spw, &gstate.camera, false);
				} else {
					gstate.stats.chunks_rendered = 0;
				}

				struct screen* active_screen
					= gstate.current_screen == &screen_ingame ?
						  screen_get_player(0) :
						  gstate.current_screen;

#ifndef PLATFORM_DS
				if(active_screen->render3D) {
					gfx_fog(false);
					active_screen->render3D(active_screen, gstate.camera.view);
				}
#endif

				if(render_world) {
					gfx_fog(false);
					particle_render(
						gstate.camera.view,
						(vec3) {gstate.camera.x, gstate.camera.y, gstate.camera.z},
						tick_delta);
					entities_client_render(gstate.entities, &gstate.camera,
										   spw, tick_delta);
					gfx_fog(true);

					#ifdef GFX_FANCY_LIQUIDS
					world_render(spw, &gstate.camera, true);
					#endif

					#ifdef GFX_CLOUDS
					if(spw->dimension == WORLD_DIM_OVERWORLD)
						gutil_clouds(gstate.camera.view,
						daytime_brightness(daytime));
					#endif

					world_render_adopt(spw);
					if(spw == &gstate.world_nether)
						s_nether_adopted = true;

					if(gstate.panorama_capture.active) {
						panorama_capture_save_face();
						gfx_viewport_reset();
						gfx_end_panorama_capture();
					}
					}

#ifdef PLATFORM_DS
				/* after entities and particles: render3D also draws the
				 * crosshair, which must stay in front of them */
				if(active_screen->render3D) {
					gfx_fog(false);
					active_screen->render3D(active_screen, gstate.camera.view);
				}
#endif
				} /* spw block */
				gfx_mode_gui();

				/* only with the world: see the split-screen overlay above */
				if(render_world && gstate.in_water) {
					gfx_bind_texture(&texture_water);
					gutil_texquad_col(0, 0, -gstate.camera.rx / GLM_PI * 256,
										gstate.camera.ry / GLM_PI * 256, 512,
										512 * (float)gfx_height() / (float)gfx_width(),
										gfx_width(), gfx_height(), 0xFF, 0xFF, 0xFF,
										WATER_ALPHA);
				} else if(render_world && gstate.in_lava) {
					gfx_bind_texture(&texture_lava);
					gutil_texquad_col(0, 0, -gstate.camera.rx / GLM_PI * 256,
										gstate.camera.ry / GLM_PI * 256, 512,
										512 * (float)gfx_height() / (float)gfx_width(),
										gfx_width(), gfx_height(), 0xFF, 0xFF, 0xFF,
										LAVA_ALPHA);
				}
				if(render_world)
					main_render_pumpkin_blur(gfx_width(), gfx_height());
#ifdef SPLITSCREEN
			}
			gfx_viewport_reset();
			gfx_scissor(false, 0, 0, 0, 0);
#endif // SPLITSCREEN
		}

		hitch_render_ms = time_diff_s(_prof_render0, time_get()) * 1000.0f;
		gstate.stats.prof_render_ms = gstate.stats.prof_render_ms * 0.9f
			+ hitch_render_ms * 0.1f;

		ptime_t _prof_gui0 = time_get();
#ifdef PLATFORM_DS
		/* every frame without the bottom screen only checks whether the 2D
		 * pass would draw something else than shown there */
		if(!ds_gui_frame) {
			ds_gui_pass_begin(false);
			render_2d_pass();
			ds_gui_dirty = gfx_ds_gui_hash_end() != ds_gui_shown_hash;
		}
#else
		if(!rendered_2d && !skip_render) {
			#ifdef PLATFORM_PC
			ptime_t _prof_gui_screen0 = time_get();
			#endif
			render_2d_pass();
			#ifdef PLATFORM_PC
			hitch_gui_screen_ms
				= time_diff_s(_prof_gui_screen0, time_get()) * 1000.0f;
			#endif
		}
#endif

#ifdef SPLITSCREEN
		if(splitscreen_enabled() && render_world) {
			#ifdef PLATFORM_PC
			ptime_t _prof_gui_split0 = time_get();
			#endif
			splitscreen_load_player(0);
			#ifdef PLATFORM_PC
			hitch_gui_split_ms
				= time_diff_s(_prof_gui_split0, time_get()) * 1000.0f;
			#endif
		}
#endif

		if(input_pressed(IB_SCREENSHOT, 0)) {
			#ifdef PLATFORM_PC
			ptime_t _prof_gui_screenshot0 = time_get();
			#endif
			size_t width, height;
			gfx_copy_framebuffer(NULL, &width, &height);

			void* image = malloc(width * height * 4);

			if(image) {
				gfx_copy_framebuffer(image, &width, &height);

				/* Screenshots must be opaque. The GUI and the crosshair are drawn
				 * with alpha blending, so the framebuffer's alpha channel is < 255
				 * where they were drawn -- saved as 32-bit RGBA they would come out
				 * transparent. Force every pixel's alpha to fully opaque. */
				uint8_t* px = image;
				for(size_t i = 0; i < width * height; i++)
					px[i * 4 + 3] = 0xFF;

				char name[64];
#ifdef PLATFORM_WII
				snprintf(name, sizeof(name), "%ld.png", (long)time(NULL));
#else
				snprintf(name, sizeof(name), "%s/%ld.png", g_pictures_dir, (long)time(NULL));
#endif
				lodepng_encode32_file(name, image, width, height);
				free(image);
			}
			#ifdef PLATFORM_PC
			hitch_gui_screenshot_ms
				= time_diff_s(_prof_gui_screenshot0, time_get()) * 1000.0f;
			#endif
		}

#ifdef PLATFORM_PC
		ptime_t _prof_gui_pc_update0 = time_get();
		pc_update();
		hitch_gui_pc_update_ms
			= time_diff_s(_prof_gui_pc_update0, time_get()) * 1000.0f;
#endif
		hitch_gui_ms = time_diff_s(_prof_gui0, time_get()) * 1000.0f;
		gstate.stats.prof_gui_ms = gstate.stats.prof_gui_ms * 0.9f
			+ hitch_gui_ms * 0.1f;

	#ifdef PLATFORM_PC
		ptime_t _prof_sound0 = time_get();
	#endif

		sound_update();

	#ifdef PLATFORM_PC
		hitch_sound_ms = time_diff_s(_prof_sound0, time_get()) * 1000.0f;

		ptime_t _prof_input0 = time_get();
	#endif

		input_poll();

	#ifdef PLATFORM_PC
		hitch_input_ms = time_diff_s(_prof_input0, time_get()) * 1000.0f;
	#endif

		ptime_t _prof_finish0 = time_get();
		gfx_finish(true);
		hitch_finish_ms = time_diff_s(_prof_finish0, time_get()) * 1000.0f;
		gstate.stats.prof_finish_ms = gstate.stats.prof_finish_ms * 0.9f
			+ hitch_finish_ms * 0.1f;
	}

	lobby_client_shutdown();
#ifdef PLATFORM_DS
	net_ds_stop();
#endif
	config_save_settings(&gstate.config_user);

	if (gstate.reboot) {
#ifdef PLATFORM_WII
		char cwd[256];
		char dolpath[256];
		if (getcwd(cwd, sizeof cwd)
		   && snprintf(dolpath, sizeof dolpath, "%s/boot.dol", cwd)
				  < (int) sizeof dolpath) {
			boot_dol(dolpath, dolpath);
		} else {
			boot_dol("boot.dol", NULL);
		}
#endif
#ifdef PLATFORM_PC
		boot_dol("boot.dol", NULL);
#endif
	}

#ifdef PLATFORM_DS
	/* regular quit: do not report the exit() that follows the return */
	debug_log_allow_exit();
#endif
	return 0;
}
