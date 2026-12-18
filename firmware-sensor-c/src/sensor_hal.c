#include "sensor_hal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SIMULATION_MODE

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double rand_unit(void) {
    return (double)rand() / (double)RAND_MAX;
}

static float rand_jitter(float amplitude) {
    return (float)((rand_unit() * 2.0 - 1.0) * (double)amplitude);
}

void sensor_hal_init(uint32_t seed) {
    if (seed == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        seed = (uint32_t)(ts.tv_nsec ^ ts.tv_sec);
    }
    srand(seed);
}

uint64_t sensor_hal_get_time_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

void sensor_hal_sleep_ms(uint32_t ms) {
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000U);
    req.tv_nsec = (long)(ms % 1000U) * 1000000L;
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
        /* Resume remaining sleep on signal interrupt */
    }
}

SensorReading sensor_hal_read(const SensorProfile *profile, double anomaly_prob) {
    SensorReading r;
    r.temperature_c = profile->base_temp_c + rand_jitter(1.2f);
    r.humidity_pct  = profile->base_humidity_pct + rand_jitter(2.5f);
    r.power_watts   = profile->base_power_watts + rand_jitter(profile->base_power_watts * 0.08f);
    r.voltage       = profile->base_voltage + rand_jitter(1.8f);
    r.anomaly_injected = false;

    if (r.humidity_pct < 10.0f) r.humidity_pct = 10.0f;
    if (r.humidity_pct > 99.0f) r.humidity_pct = 99.0f;
    if (r.power_watts < 0.0f)   r.power_watts = 0.0f;

    if (anomaly_prob > 0.0 && rand_unit() < anomaly_prob) {
        r.anomaly_injected = true;
        if (rand_unit() < 0.5) {
            /* Overheat spike (> 45.0 C) */
            r.temperature_c = 46.5f + (float)(rand_unit() * 8.5);
        } else {
            /* Power surge spike (> 2200.0 W) */
            r.power_watts = 2280.0f + (float)(rand_unit() * 900.0);
        }
    }

    return r;
}

int sensor_hal_transport_connect(const char *host, uint16_t port) {
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    int gai_err = getaddrinfo(host, port_str, &hints, &res);
    if (gai_err != 0) {
        fprintf(stderr, "[HAL] getaddrinfo(%s:%s) failed: %s\n",
                host, port_str, gai_strerror(gai_err));
        return -1;
    }

    int sock = -1;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sock < 0) {
            continue;
        }
        if (connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
            break;
        }
        close(sock);
        sock = -1;
    }

    freeaddrinfo(res);
    return sock;
}

int sensor_hal_transport_send(int handle, const void *buf, size_t len) {
    if (handle < 0) {
        return -1;
    }
    const uint8_t *ptr = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(handle, ptr + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

void sensor_hal_transport_close(int handle) {
    if (handle >= 0) {
        close(handle);
    }
}

#else
/* ============================================================================
 * Embedded MCU Target (ESP32 / STM32 + lwIP / FreeRTOS) HAL Stubs
 * Replace with board-specific ADC/I2C drivers (e.g. BME280, PZEM-004T) & lwIP.
 * ============================================================================ */

void sensor_hal_init(uint32_t seed) {
    (void)seed;
    /* HAL_Init(); / esp_timer_init(); */
}

uint64_t sensor_hal_get_time_ms(void) {
    /* return (uint64_t)(esp_timer_get_time() / 1000ULL); */
    return 0ULL;
}

void sensor_hal_sleep_ms(uint32_t ms) {
    (void)ms;
    /* vTaskDelay(pdMS_TO_TICKS(ms)); */
}

SensorReading sensor_hal_read(const SensorProfile *profile, double anomaly_prob) {
    (void)anomaly_prob;
    SensorReading r = {
        .temperature_c = profile ? profile->base_temp_c : 25.0f,
        .humidity_pct  = profile ? profile->base_humidity_pct : 50.0f,
        .power_watts   = profile ? profile->base_power_watts : 100.0f,
        .voltage       = profile ? profile->base_voltage : 220.0f,
        .anomaly_injected = false
    };
    return r;
}

int sensor_hal_transport_connect(const char *host, uint16_t port) {
    (void)host;
    (void)port;
    return -1;
}

int sensor_hal_transport_send(int handle, const void *buf, size_t len) {
    (void)handle;
    (void)buf;
    (void)len;
    return -1;
}

void sensor_hal_transport_close(int handle) {
    (void)handle;
}

#endif /* SIMULATION_MODE */
