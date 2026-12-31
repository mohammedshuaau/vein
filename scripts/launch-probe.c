// Test launcher-only fallback matching without invoking a desktop application.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t event;
static void vein_post(uint32_t value) { assert(!event); event = value; }
#include "../src/platform/launch.h"

int main(void) {
    const uint8_t target[] = "sample-app";
    const size_t length = sizeof target - 1;
    assert(bind_launch(target, length, 8));
    accepted_launch(target, length - 1);
    accepted_launch((const uint8_t *)"sample-alt", length);
    assert(!event);
    accepted_launch(target, length);
    accepted_launch(target, length);
    assert(event == (0x40000000u | 8));
    event = 0;
    assert(bind_launch(target, length, 9));
    assert(bind_launch(NULL, 0, 9));
    accepted_launch(target, length);
    assert(!event);
    assert(!bind_launch(target, sizeof target, 10));
    puts("App watch fallback passed: exact match, duplicate, cancellation, embedded zero");
}
