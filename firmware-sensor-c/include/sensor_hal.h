#ifndef SENSOR_HAL_H
#define SENSOR_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *device_id;
    float base_temp_c;
    float base_humidity_pct;
    float base_power_watts;
    float base_voltage;
} SensorProfile;

typedef struct {
    float temperature_c;
    float humidity_pct;
    float power_watts;
    float voltage;
    bool  anomaly_injected;
} SensorReading;

void     sensor_hal_init(uint32_t seed);
uint64_t sensor_hal_get_time_ms(void);
void     sensor_hal_sleep_ms(uint32_t ms);

SensorReading sensor_hal_read(const SensorProfile *profile, double anomaly_prob);

int  sensor_hal_transport_connect(const char *host, uint16_t port);
int  sensor_hal_transport_send(int handle, const void *buf, size_t len);
void sensor_hal_transport_close(int handle);

#endif /* SENSOR_HAL_H */
