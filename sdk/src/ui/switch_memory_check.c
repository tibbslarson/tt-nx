/*
 * tt-nx (2026-12-03): the start-up memory check.
 *
 * Started from the album (or from a homebrew menu opened there while a game holds the real one), an NRO runs as a
 * library applet with about 400 MB; the guest's memory setup alone needs more, so the first large allocation threw
 * std::bad_alloc, nobody caught it, abort() ran and Atmosphere showed its error screen (run42's crash log).
 *
 * This runs first in main, before the runtime allocates anything large and before any guest, GPU or audio thread
 * exists. With too little memory it allocates nothing more: it prints a few lines on libnx's text console, waits for
 * + and returns, and main returns to hbloader, which is safe here (the threads that make a late return unsafe,
 * windowed_app_main_switch.cpp, have not been started). No abort, so no crash report.
 *
 * A C file: switch.h's typedefs collide with the SDK's C++ headers.
 */
#include <switch.h>

#include <stdbool.h>
#include <stdio.h>

/* Title takeover gives about 3.2 GB; the album about 0.4 GB. The game needs about 2 GB (guest memory, GPU, code). */
#define REX_MEMORY_NEEDED (1536ull * 1024 * 1024)

bool RexSwitchMemoryCheck(void) {
  u64 total = 0;
  if (R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0)) || total >= REX_MEMORY_NEEDED)
    return true;

  consoleInit(NULL);
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  PadState pad;
  padInitializeDefault(&pad);
  printf("\n  Table Tennis cannot start: it got %llu MB of memory and needs about 2 GB.\n\n",
         (unsigned long long)(total >> 20));
  printf("  Homebrew started from the album (or from a homebrew menu opened while\n");
  printf("  another game is still running) gets too little memory.\n\n");
  printf("  1. Close the running software: HOME, then X on it.\n");
  printf("  2. Hold R while starting any game you own, then pick Table Tennis\n");
  printf("     in the homebrew menu.\n\n");
  printf("  Press + to exit.\n");
  consoleUpdate(NULL);
  while (appletMainLoop()) {
    padUpdate(&pad);
    if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
    svcSleepThread(16000000);
  }
  consoleExit(NULL);
  return false;
}
