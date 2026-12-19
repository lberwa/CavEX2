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

#ifndef NET_DS_H
#define NET_DS_H

#include <stdbool.h>
#include <stddef.h>

/* Nintendo DS(i) Wi-Fi: connects in a background thread with the access
 * point stored in the firmware (Wi-Fi settings of the console), like
 * net_init() on the Wii. extra_open_ssid ("" = none) adds an open network
 * to those, e.g. "melonAP" for the melonDS emulator. */
void net_ds_start(const char* extra_open_ssid);
/* true once connected and an IP address was assigned */
bool net_ds_ready(void);
/* where the connection stands, for status lines ("Wi-Fi: scanning ...") */
const char* net_ds_status(void);
/* short form for the diagnostics line ("connected", "searching", ...) */
const char* net_ds_status_short(void);
/* dswifi internals for the diagnostics line: sgIP's clock (stops when its
 * IP thread does not run), socket slots in use and slots still closing */
void net_ds_ip_diag(char* out, size_t size);
/* the last messages dswifi/calico printed on the ARM9 (dietPrint): line k
 * (0 = newest) or NULL, and how many there were in total */
const char* net_ds_wifi_log(int k);
unsigned net_ds_wifi_log_count(void);
/* the network stopped answering (connect or DNS failed): drop the access
 * point and connect again */
void net_ds_reconnect(void);
/* disconnects and stops the wireless hardware (before the game exits) */
void net_ds_stop(void);

#endif
