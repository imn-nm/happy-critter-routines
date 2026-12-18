/*
 * What LVGL does when one of its own checks fails (a memory request it could not get, a NULL where
 * there must be an object). Its default is "while(1);": the screen stayed lit and frozen for good,
 * until the battery was flat (2026-12-04, and the audit of 2026-12-17). Here it restarts the chip
 * instead: abort() goes through ESP-IDF's panic handler, which prints where it happened and reboots,
 * and MyToki comes back with its kept day a few seconds later.
 *
 * LVGL includes this file itself (CONFIG_LV_ASSERT_HANDLER_INCLUDE in sdkconfig.defaults, as a path
 * from its own src/misc folder), after it has set the default, so the default is taken back first.
 */
#pragma once
#include <stdlib.h>
#undef LV_ASSERT_HANDLER
#define LV_ASSERT_HANDLER abort();
