/* ds18b20_internal.h — internal API shared among the ds18b20 files. */

#pragma once

#include <stdint.h>

#include "config.h"
#include "onewire_bus.h"
#include "ds18b20.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* ── DS18B20 timing ───────────────────────────────────────── */

/* 12-bit conversion takes up to 750 ms (datasheet). */
#define DS18B20_CONVERT_TIME_US  750000

/* Normal read interval: refresh the cached temperature every 60 s.  A failed
 * read retries immediately so the persistent-failure detection (D11) stays fast
 * instead of being throttled by this interval. */
#define DS18B20_READ_INTERVAL_US  (60 * 1000000LL)

/* D10: probe a currently-absent sensor every N runtime ticks (5 × 200 ms = 1 s). */
#define DS18B20_PROBE_INTERVAL_TICKS 5

/* D11: a previously-valid sensor is a "persistent failure" after this many
 * consecutive failed reads (~4 × 750 ms ≈ 3 s).  The same count marks the sensor
 * absent so it is re-probed (D10). */
#define DS18B20_PERSISTENT_FAILURE_READS 4

/* ── DS18B20 commands ─────────────────────────────────────── */

#define DS18B20_CMD_CONVERT_TEMP       0x44
#define DS18B20_CMD_READ_SCRATCHPAD    0xBE

/* ── Sensor state ─────────────────────────────────────────── */

typedef struct {
    onewire_bus_handle_t bus;
    SemaphoreHandle_t lock;      /* static mutex, serialises the state below (A09/A33) */
    StaticSemaphore_t lock_buffer;
    bool present;               /* currently detected (responds to a reset) */
    bool valid;                 /* a valid reading is cached */
    bool ever_valid;            /* a valid reading was obtained at least once */
    bool converting;            /* a conversion is in flight */
    int64_t convert_started_us; /* when the in-flight conversion started */
    int64_t next_read_us;       /* when the next conversion may start */
    float temperature_c;        /* last cached temperature */
    uint32_t consecutive_failures; /* consecutive failed read cycles */
    uint32_t probe_countdown;   /* ticks until the next absent-sensor probe */
} Ds18b20Sensor;

extern Ds18b20Sensor ds18b20_sensor;

/* Create the 1-wire bus on FAN_DS18B20_GPIO (F09).  On failure the handle stays
 * NULL and no resource is retained.  Shared by ds18b20_init() and the
 * bus-recovery path in ds18b20_update(). */
esp_err_t ds18b20_bus_create(void);
