// SPDX-License-Identifier: ZPL-2.1
// SPDX-FileCopyrightText: Copyright fincs, devkitPro
#include <calico.h>

#ifdef ENABLE_MAXMOD
#include <maxmod7.h>
#endif

int main(int argc, char* argv[])
{
	// Read settings from NVRAM
	envReadNvramSettings();

	// Set up extended keypad server (X/Y/hinge)
	keypadStartExtServer();

	// Configure and enable VBlank interrupt
	lcdSetIrqMask(DISPSTAT_IE_ALL, DISPSTAT_IE_VBLANK);
	irqEnable(IRQ_VBLANK);

	// Set up RTC
	rtcInit();
	rtcSyncTime();

	// Initialize power management
	pmInit();

#ifdef ENABLE_LOG
	// Set up ARM7->ARM9 debug output
	dietPrintSetFunc(debugOutput);
	dietPrint("[ARM7] Component start\n");
#endif

#ifdef ENABLE_BLKDEV
	// Set up block device peripherals
	blkInit();
#endif

	// Set up touch screen driver
	touchInit();
	touchStartServer(80, MAIN_THREAD_PRIO);

#ifdef ENABLE_SOUND
	// Set up sound and mic driver
	// CavEX2 change: below the Wi-Fi threads (SDIO 0x10, ar6k 0x11, wlmgr
	// 0x14) instead of above them (0x0C). On the DSi a sound command
	// preempting an SDIO transfer made it fail ("[AR6K] DevSendPacket fail",
	// "DevRecvPacket fail"); the ar6k driver never recovers, the Wi-Fi
	// stays dead until the console is restarted.
	soundStartServer(MAIN_THREAD_PRIO-0x04);
	micStartServer(MAIN_THREAD_PRIO-0x18);
#endif

	// TODO: Set up camera driver

#ifdef ENABLE_WLMGR
	// Set up wireless manager
	wlmgrStartServer(MAIN_THREAD_PRIO-8);
#endif

#ifdef ENABLE_MAXMOD
	// Set up Maxmod
	mmInstall(MAIN_THREAD_PRIO+1);
#endif

	// Main loop (mostly idle)
	while (pmMainLoop()) {
		threadWaitForVBlank();
	}

	return 0;
}
