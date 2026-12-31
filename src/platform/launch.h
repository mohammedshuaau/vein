// Launcher-scoped fallback. Opening happens on several threads, so a short lock guards what is watched for.
#pragma once
#include <stdatomic.h>
#include <string.h>

static atomic_flag launch_busy = ATOMIC_FLAG_INIT;

static void launch_enter(void) { while (atomic_flag_test_and_set_explicit(&launch_busy, memory_order_acquire)) {} }
static void launch_leave(void) { atomic_flag_clear_explicit(&launch_busy, memory_order_release); }

static uint8_t launch_target[4096];
static size_t launch_length;
static uint32_t launch_id;

static int32_t bind_launch(const uint8_t *target, size_t n, uint32_t id) {
    int32_t fits = !n || (target && n <= sizeof launch_target && !memchr(target, 0, n));
    launch_enter();
    memset(launch_target, 0, sizeof launch_target);
    launch_length = fits ? n : 0;
    if (launch_length) memcpy(launch_target, target, n);
    launch_id = id;
    launch_leave();
    return fits;
}

static void accepted_launch(const uint8_t *target, size_t n) {
    launch_enter();
    int seen = n && n == launch_length && !memcmp(target, launch_target, n);
    uint32_t id = launch_id;
    if (seen) launch_length = 0;
    launch_leave();
    if (seen) vein_post(0x40000000u | id);
}
