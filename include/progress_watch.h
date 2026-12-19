/* SPDX-License-Identifier: Apache-2.0 */
/** @file Optional progress checks. Include after LOG_MODULE_REGISTER. */
#ifndef APP_PROGRESS_WATCH_H_
#define APP_PROGRESS_WATCH_H_

#if defined(CONFIG_TASK_WDT)
#include <zephyr/task_wdt/task_wdt.h>

/** @brief Arm only for work with a finite expected duration. */
static inline int progress_start(void)
{
    int channel = task_wdt_add(180000U, NULL, NULL);

    if (channel < 0) {
        LOG_ERR("Progress watch unavailable: %d", channel);
    }
    return channel;
}

static inline void progress_feed(int channel)
{
    if (channel >= 0) {
        (void)task_wdt_feed(channel);
    }
}

static inline void progress_stop(int channel)
{
    if (channel >= 0) {
        (void)task_wdt_delete(channel);
    }
}
#else
static inline int progress_start(void) { return -1; }
static inline void progress_feed(int channel) { (void)channel; }
static inline void progress_stop(int channel) { (void)channel; }
#endif

#endif
