#ifndef SENSORS_H
#define SENSORS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  bool env_valid;
  int32_t temperature_milli_celsius;
  uint32_t humidity_milli_percent;
  bool pressure_valid;
  float pressure_hpa;
  bool light_valid;
  float illuminance_lux;
  float uv_index;
  bool air_valid;
  uint16_t eco2_ppm;
  uint16_t tvoc_ppb;
  float sound_level_db;
} sensor_readings_t;

void sensors_init(void);
void sensors_read(sensor_readings_t *readings);

#endif
