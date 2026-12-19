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

#ifdef PLATFORM_DS

#include <nds.h>
#include <dswifi9.h>
#include <wfc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <calico/nds/wlmgr.h>
#include <calico/system/dietprint.h>
#include <calico/system/tick.h>
#include <mbedtls/platform.h>
#include <mbedtls/platform_time.h>

#include "net_ds.h"
#include "thread.h"

static volatile bool wifi_ready = false;
static volatile bool wifi_stop = false;
static volatile bool wifi_init_failed = false;
static volatile bool wifi_reconnect = false;
static bool wifi_started = false;
static u64 wifi_start_ticks = 0; /* when the Wi-Fi stack was started */
static char extra_ssid[33] = "";

/* one more connection slot: an open network (no encryption) */
static void add_open_network(const char* ssid) {
	WfcConnSlot slot;
	memset(&slot, 0, sizeof(slot));
	size_t len = strlen(ssid);
	if(len == 0 || len > sizeof(slot.ssid))
		return;
	memcpy(slot.ssid, ssid, len);
	slot.ssid_len = (u16)len;
	slot.conn_type = WfcConnType_WepNormal;
	slot.wep_mode = WfcWepMode_Open;
	slot.mtu = 1400;
	wfcLoadSlot(&slot);
}

/* dswifi's IP thread (sgIP_Timer every 50 ms: TCP sending, retransmits and
 * ACKs, DNS retries, ARP, DHCP, even sgIP's clock) is created inside
 * Wifi_InitDefault() with the priority of the calling thread. Called from a
 * worker below the world server and the chunk mesher it starved whenever
 * those were busy: the DSi stopped sending (the host saw 15 s of silence)
 * and DNS, the lobby and the LAN search died with it. So initialise from a
 * short-lived thread just above the main thread; the IP thread only wakes
 * every 50 ms and costs little up there. */
/* dswifi and calico report their errors through dietPrint ("[WFC] Out of
 * netbuf TX mem", DHCP, WPA, disconnects), which normally goes nowhere on
 * real hardware. Keep the last lines for the diagnostics screen. The
 * callback runs in whatever thread printed, also dswifi's own ones. */
#define WIFI_LOG_LINES 8
#define WIFI_LOG_LEN 40
static char wifi_log[WIFI_LOG_LINES][WIFI_LOG_LEN];
static char wifi_log_cur[WIFI_LOG_LEN];
static unsigned wifi_log_cur_len = 0;
static volatile unsigned wifi_log_total = 0;

static void wifi_log_putc(char c) {
	if(c == '\n' || wifi_log_cur_len == WIFI_LOG_LEN - 1) {
		wifi_log_cur[wifi_log_cur_len] = 0;
		if(wifi_log_cur_len) {
			unsigned slot = wifi_log_total % WIFI_LOG_LINES;
			memcpy(wifi_log[slot], wifi_log_cur, wifi_log_cur_len + 1);
			wifi_log_total++;
		}
		wifi_log_cur_len = 0;
		if(c == '\n')
			return;
	}
	if(c >= 32 && c < 127)
		wifi_log_cur[wifi_log_cur_len++] = c;
}

static void wifi_log_print(const char* buf, size_t size) {
	ArmIrqState st = armIrqLockByPsr();
	for(size_t i = 0; i < size; i++)
		wifi_log_putc(buf ? buf[i] : ' ');
	armIrqUnlockByPsr(st);
}

const char* net_ds_wifi_log(int k) {
	unsigned total = wifi_log_total;
	if(k < 0 || (unsigned)k >= total || k >= WIFI_LOG_LINES)
		return NULL;
	return wifi_log[(total - 1 - (unsigned)k) % WIFI_LOG_LINES];
}

unsigned net_ds_wifi_log_count(void) {
	return wifi_log_total;
}

static int net_ds_init_thread(void* arg) {
	(void)arg;
	if(!Wifi_InitDefault(INIT_ONLY))
		wifi_init_failed = true;
	return 0;
}

static void net_ds_init_wifi(void) {
	wifi_start_ticks = tickGetCount();
	dietPrintSetFunc(wifi_log_print);
	static Thread init;
	static u8 init_stack[8 * 1024] __attribute__((aligned(8)));
	threadPrepare(&init, net_ds_init_thread, NULL,
				  &init_stack[sizeof(init_stack)], MAIN_THREAD_PRIO - 1);
	threadAttachLocalStorage(&init, NULL);
	threadStart(&init);
	threadJoin(&init);
}

/* Connects with the firmware's Wi-Fi settings and keeps retrying while the
 * access point cannot be reached. Runs below the main thread. */
static void* net_ds_thread(void* arg) {
	(void)arg;
	if(wifi_init_failed)
		return NULL;
	if(extra_ssid[0])
		add_open_network(extra_ssid);

	while(!wifi_stop) {
		Wifi_AutoConnect();
		int status;
		do {
			thread_msleep(100);
			status = Wifi_AssocStatus();
		} while(!wifi_stop
				&& (status == ASSOCSTATUS_SEARCHING
					|| status == ASSOCSTATUS_ASSOCIATING
					|| status == ASSOCSTATUS_ACQUIRINGDHCP));

		if(status == ASSOCSTATUS_ASSOCIATED) {
			wifi_ready = true;
			/* watch the link; reconnect when it drops */
			while(!wifi_stop && !wifi_reconnect
				  && Wifi_AssocStatus() == ASSOCSTATUS_ASSOCIATED)
				thread_msleep(100);
			wifi_ready = false;
			if(wifi_reconnect && !wifi_stop) {
				/* associated on paper, but nothing gets through any more */
				wifi_reconnect = false;
				Wifi_DisconnectAP();
				for(int i = 0; i < 20 && Wifi_AssocStatus() != ASSOCSTATUS_DISCONNECTED;
					i++)
					thread_msleep(100);
				continue; /* connect again at once */
			}
		}
		for(int i = 0; i < 30 && !wifi_stop; i++)
			thread_msleep(100);
	}
	return NULL;
}

void net_ds_start(const char* extra_open_ssid) {
	static struct thread t;
	static bool started = false;
	if(started)
		return;
	started = true;
	snprintf(extra_ssid, sizeof(extra_ssid), "%s",
			 extra_open_ssid ? extra_open_ssid : "");
	wifi_started = true;
	net_ds_init_wifi();
	thread_create(&t, net_ds_thread, NULL, 50);
}

bool net_ds_ready(void) {
	return wifi_ready;
}

const char* net_ds_status_short(void) {
	if(wifi_init_failed)
		return "no Wi-Fi hardware";
	switch(wfcGetStatus()) {
		case WfcStatus_Scanning: return "Wi-Fi searching";
		case WfcStatus_Connecting: return "Wi-Fi connecting";
		case WfcStatus_AcquiringIP: return "Wi-Fi getting IP";
		case WfcStatus_Connected: return "Wi-Fi connected";
		default: return "Wi-Fi disconnected";
	}
}

/* exported by dswifi 2.1.0 (sgIP_sockets.c / sgIP.c); layout of
 * sgIP_socket_data, flags from sgIP_sockets.h */
#define SGIP_SLOTS 32
#define SGIP_FLAG_ALLOCATED 0x8000
#define SGIP_FLAG_CLOSING 0x1000
struct sgip_socket_data {
	unsigned int flags;
	void* conn_ptr;
};
extern unsigned long sgIP_timems;
extern struct sgip_socket_data socketlist[SGIP_SLOTS];

void net_ds_ip_diag(char* out, size_t size) {
	int used = 0, closing = 0;
	for(int i = 0; i < SGIP_SLOTS; i++) {
		if(socketlist[i].flags & SGIP_FLAG_ALLOCATED)
			used++;
		if(socketlist[i].flags & SGIP_FLAG_CLOSING)
			closing++;
	}
	unsigned up = (unsigned)((tickGetCount() - wifi_start_ticks) / TICK_FREQ);
	/* both count from the Wi-Fi start: an ip clock far behind "up" means
	 * dswifi's IP thread stopped or starved */
	snprintf(out, size, "ip clock %lus of %us, slots %d/%d, closing %d",
			 sgIP_timems / 1000, up, used, SGIP_SLOTS, closing);
}

void net_ds_reconnect(void) {
	if(wifi_ready)
		wifi_reconnect = true;
}

const char* net_ds_status(void) {
	static char text[64];
	if(wifi_init_failed)
		return "Wi-Fi: no wireless hardware";
	const char* what;
	switch(wfcGetStatus()) {
		case WfcStatus_Scanning: what = "searching"; break;
		case WfcStatus_Connecting: what = "connecting"; break;
		case WfcStatus_AcquiringIP: what = "getting an IP address"; break;
		case WfcStatus_Connected: what = "connected"; break;
		default: what = "no access point found"; break;
	}
	snprintf(text, sizeof(text), "Wi-Fi: %s (%u networks set up)", what,
			 wfcGetNumSlots());
	return text;
}

void net_ds_stop(void) {
	if(!wifi_started)
		return; /* settings.ds_wifi = false: nothing to stop */
	wifi_stop = true;
	wifi_ready = false;
	if(wlmgrGetState() == WlMgrState_Stopped)
		return;
	Wifi_DisconnectAP();
	wlmgrStop();
	/* calico wants the app to exit within a second; do not wait longer */
	for(int i = 0; i < 50 && wlmgrGetState() != WlMgrState_Stopped; i++)
		thread_msleep(10);
}

/* mbedTLS (MBEDTLS_PLATFORM_MS_TIME_ALT): milliseconds of a monotonic
 * clock */
mbedtls_ms_time_t mbedtls_ms_time(void) {
	return (mbedtls_ms_time_t)(tickGetCount() / (TICK_FREQ / 1000));
}

/* The DS has no hardware random generator. One output byte folds many
 * samples of timing jitter: a busy loop counts against the scanline counter
 * and the system tick timer, which drift apart through interrupts (Wi-Fi,
 * sound, VBlank) and the ARM7 sharing the bus. The fold (multiply, rotate,
 * xor) spreads every sampled bit over the byte. */
static uint32_t entropy_state = 0x9E3779B9u;

static uint32_t entropy_sample(void) {
	uint32_t start_line = REG_VCOUNT;
	uint32_t spins = 0;
	while(REG_VCOUNT == start_line && spins < 100000)
		spins++;
	return spins ^ ((uint32_t)tickGetCount() << 7) ^ (uint32_t)REG_VCOUNT;
}

static uint8_t entropy_byte(void) {
	uint32_t h = entropy_state;
	for(int i = 0; i < 24; i++) {
		h ^= entropy_sample();
		h *= 0x01000193u;
		h = (h << 13) | (h >> 19);
	}
	entropy_state = h;
	return (uint8_t)(h ^ (h >> 8) ^ (h >> 16) ^ (h >> 24));
}

/* mbedTLS (MBEDTLS_PSA_DRIVER_GET_ENTROPY): fill output with random bytes */
int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,
								 size_t* estimate_bits, unsigned char* output,
								 size_t output_size) {
	(void)flags;
	static bool seeded = false;
	if(!seeded) {
		/* differs per console and session; not secret, but not constant */
		entropy_state ^= (uint32_t)time(NULL) ^ (uint32_t)tickGetCount();
		seeded = true;
	}
	for(size_t i = 0; i < output_size; i++)
		output[i] = entropy_byte();
	if(estimate_bits)
		*estimate_bits = output_size * 8;
	return 0;
}

#endif
