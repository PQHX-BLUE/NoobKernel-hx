#pragma once

#include <misc/stddef.h>

tick_t tick();
void timer_init();

/* watchdog: auto-shutdown after 30s of no UART output */
#define WATCHDOG_TIMEOUT_TICKS 3000  /* 100 Hz * 30 sec */
extern volatile uint64_t watchdog_ticks;
extern volatile bool watchdog_enabled;
