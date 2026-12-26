/*
 * OSM: the regulator shutdowns counted across the restart that clears them
 * (src/power/osm_guard.rs, TripLog). RTC memory keeps its content over
 * software resets (esp_restart, panic, watchdog), not over a power loss.
 */

#include <stdint.h>

#include "esp_attr.h"
#include "esp_system.h"
#include "esp_timer.h"

typedef struct {
    uint32_t magic;
    uint32_t count;
    int64_t elapsed_base_us;
} osm_trip_log_t;

_Static_assert(sizeof(osm_trip_log_t) == 16, "TripLog in osm_guard.rs");

static RTC_NOINIT_ATTR osm_trip_log_t s_trips;

/* the uptime counts on after the restart */
static void carry_uptime(void)
{
    if (s_trips.count) {
        s_trips.elapsed_base_us += esp_timer_get_time();
    }
}

osm_trip_log_t *osm_trip_log(void)
{
    return &s_trips;
}

void osm_trip_log_register(void)
{
    esp_register_shutdown_handler(carry_uptime);
}
