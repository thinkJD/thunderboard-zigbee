#include <math.h>

#include "app/framework/include/af.h"
#include "app/framework/plugin/network-steering/network-steering.h"
#include "em_gpio.h"
#include "gpiointerrupt.h"
#include "sensors.h"
#include "sl_simple_button_instances.h"
#include "sl_simple_led_instances.h"

#define SENSOR_ENDPOINT              1
#define TVOC_ENDPOINT                2
#define UV_ENDPOINT                  3
#define SOUND_ENDPOINT               4

#define CLUSTER_ANALOG_INPUT         0x000C
#define CLUSTER_ILLUMINANCE          0x0400
#define CLUSTER_TEMPERATURE          0x0402
#define CLUSTER_PRESSURE             0x0403
#define CLUSTER_HUMIDITY             0x0405
#define CLUSTER_OCCUPANCY            0x0406
#define CLUSTER_CO2                  0x040D
#define ATTRIBUTE_MEASURED_VALUE     0x0000
#define ATTRIBUTE_OCCUPANCY          0x0000
#define ATTRIBUTE_PRESENT_VALUE      0x0055

#define PIR_PORT                     gpioPortF
#define PIR_PIN                      5

#define SENSOR_INTERVAL_MS           30000
#define JOIN_RETRY_INTERVAL_MS       30000
#define LED_BLINK_INTERVAL_MS        250
#define LEAVE_HOLD_TIME_MS           5000
#define JOIN_BOOT_DELAY_MS           5000
#define JOINED_LED_ON_MS             5000

static sl_zigbee_event_t sensor_event;
static sl_zigbee_event_t join_event;
static sl_zigbee_event_t join_led_event;
static sl_zigbee_event_t joined_led_off_event;
static sl_zigbee_event_t occupancy_event;
static uint32_t button_pressed_at_ms;

static void sensor_event_handler(sl_zigbee_event_t *event);
static void join_event_handler(sl_zigbee_event_t *event);
static void join_led_event_handler(sl_zigbee_event_t *event);
static void joined_led_off_event_handler(sl_zigbee_event_t *event);
static void occupancy_event_handler(sl_zigbee_event_t *event);
static void pir_interrupt_handler(uint8_t pin);
static void write_attribute(uint8_t endpoint, EmberAfClusterId cluster, EmberAfAttributeId attribute,
                            void *value, EmberAfAttributeType type);
static void write_analog_input(uint8_t endpoint, float value);
static void show_joined(void);
static bool is_joined(void);

void emberAfMainInitCallback(void)
{
  sensors_init();

  sl_zigbee_event_init(&sensor_event, sensor_event_handler);
  sl_zigbee_event_init(&join_event, join_event_handler);
  sl_zigbee_event_init(&join_led_event, join_led_event_handler);
  sl_zigbee_event_init(&joined_led_off_event, joined_led_off_event_handler);
  sl_zigbee_event_init(&occupancy_event, occupancy_event_handler);

  GPIO_PinModeSet(PIR_PORT, PIR_PIN, gpioModeInputPullFilter, 0);
  GPIOINT_Init();
  GPIOINT_CallbackRegister(PIR_PIN, pir_interrupt_handler);
  GPIO_ExtIntConfig(PIR_PORT, PIR_PIN, PIR_PIN, true, true, true);

  sl_zigbee_event_set_active(&sensor_event);
  sl_zigbee_event_set_active(&occupancy_event);
  sl_zigbee_event_set_delay_ms(&join_event, JOIN_BOOT_DELAY_MS);
}

void emberAfStackStatusCallback(EmberStatus status)
{
  if (status == EMBER_NETWORK_UP) {
    show_joined();
  } else if (status == EMBER_NETWORK_DOWN && !is_joined()) {
    sl_led_turn_off(&sl_led_led0);
    sl_zigbee_event_set_delay_ms(&join_event, JOIN_RETRY_INTERVAL_MS);
  }
}

void emberAfPluginNetworkSteeringCompleteCallback(EmberStatus status,
                                                  uint8_t totalBeacons,
                                                  uint8_t joinAttempts,
                                                  uint8_t finalState)
{
  sl_zigbee_app_debug_print("Join %s: 0x%02X\n", status == EMBER_SUCCESS ? "done" : "failed", status);
  if (status == EMBER_SUCCESS) {
    show_joined();
  } else {
    sl_zigbee_event_set_inactive(&join_led_event);
    sl_led_turn_off(&sl_led_led0);
    sl_zigbee_event_set_delay_ms(&join_event, JOIN_RETRY_INTERVAL_MS);
  }
}

void emberAfRadioNeedsCalibratingCallback(void)
{
  sl_mac_calibrate_current_channel();
}

void sl_button_on_change(const sl_button_t *handle)
{
  if (handle != &sl_button_btn0) {
    return;
  }

  uint32_t now_ms = sl_sleeptimer_tick_to_ms(sl_sleeptimer_get_tick_count());
  if (sl_button_get_state(handle) == SL_SIMPLE_BUTTON_PRESSED) {
    button_pressed_at_ms = now_ms;
    return;
  }

  if (now_ms - button_pressed_at_ms >= LEAVE_HOLD_TIME_MS) {
    emberLeaveNetwork();
    emberClearBindingTable();
  } else if (!is_joined()) {
    sl_zigbee_event_set_active(&join_event);
  }
}

static void sensor_event_handler(sl_zigbee_event_t *event)
{
  sensor_readings_t readings = { 0 };
  sensors_read(&readings);

  if (readings.env_valid) {
    int16_t temperature = (int16_t)(readings.temperature_milli_celsius / 10);
    uint16_t humidity = (uint16_t)(readings.humidity_milli_percent / 10);
    write_attribute(SENSOR_ENDPOINT, CLUSTER_TEMPERATURE, ATTRIBUTE_MEASURED_VALUE, &temperature, ZCL_INT16S_ATTRIBUTE_TYPE);
    write_attribute(SENSOR_ENDPOINT, CLUSTER_HUMIDITY, ATTRIBUTE_MEASURED_VALUE, &humidity, ZCL_INT16U_ATTRIBUTE_TYPE);
  }
  if (readings.pressure_valid) {
    int16_t pressure_hpa = (int16_t)lroundf(readings.pressure_hpa);
    write_attribute(SENSOR_ENDPOINT, CLUSTER_PRESSURE, ATTRIBUTE_MEASURED_VALUE, &pressure_hpa, ZCL_INT16S_ATTRIBUTE_TYPE);
  }
  if (readings.light_valid) {
    float lux = readings.illuminance_lux < 1.0f ? 1.0f : readings.illuminance_lux;
    uint16_t illuminance = (uint16_t)fminf(10000.0f * log10f(lux) + 1.0f, 65534.0f);
    write_attribute(SENSOR_ENDPOINT, CLUSTER_ILLUMINANCE, ATTRIBUTE_MEASURED_VALUE, &illuminance, ZCL_INT16U_ATTRIBUTE_TYPE);
    write_analog_input(UV_ENDPOINT, readings.uv_index);
  }
  if (readings.air_valid) {
    float co2_fraction = readings.eco2_ppm / 1000000.0f;
    write_attribute(SENSOR_ENDPOINT, CLUSTER_CO2, ATTRIBUTE_MEASURED_VALUE, &co2_fraction, ZCL_FLOAT_SINGLE_ATTRIBUTE_TYPE);
    write_analog_input(TVOC_ENDPOINT, readings.tvoc_ppb);
  }
  write_analog_input(SOUND_ENDPOINT, readings.sound_level_db);

  sl_zigbee_app_debug_print("T=%ld mC RH=%lu m%% P=%d hPa L=%d lx UV=%d/10 CO2=%u TVOC=%u%s snd=%d dB\n",
                            readings.temperature_milli_celsius, readings.humidity_milli_percent,
                            (int)readings.pressure_hpa, (int)readings.illuminance_lux,
                            (int)(readings.uv_index * 10), readings.eco2_ppm, readings.tvoc_ppb,
                            readings.air_valid ? "" : " (no new data)", (int)readings.sound_level_db);

  sl_zigbee_event_set_delay_ms(event, SENSOR_INTERVAL_MS);
}

static void join_event_handler(sl_zigbee_event_t *event)
{
  if (emberAfNetworkState() != EMBER_NO_NETWORK) {
    return;
  }
  if (emberAfPluginNetworkSteeringStart() == EMBER_SUCCESS) {
    sl_zigbee_event_set_active(&join_led_event);
  } else {
    sl_zigbee_event_set_delay_ms(event, JOIN_RETRY_INTERVAL_MS);
  }
}

static void join_led_event_handler(sl_zigbee_event_t *event)
{
  sl_led_toggle(&sl_led_led0);
  sl_zigbee_event_set_delay_ms(event, LED_BLINK_INTERVAL_MS);
}

static void joined_led_off_event_handler(sl_zigbee_event_t *event)
{
  (void)event;
  sl_led_turn_off(&sl_led_led0);
}

static void occupancy_event_handler(sl_zigbee_event_t *event)
{
  uint8_t occupied = GPIO_PinInGet(PIR_PORT, PIR_PIN) ? 1 : 0;
  occupied ? sl_led_turn_on(&sl_led_led1) : sl_led_turn_off(&sl_led_led1);
  write_attribute(SENSOR_ENDPOINT, CLUSTER_OCCUPANCY, ATTRIBUTE_OCCUPANCY, &occupied, ZCL_BITMAP8_ATTRIBUTE_TYPE);
}

static void pir_interrupt_handler(uint8_t pin)
{
  (void)pin;
  sl_zigbee_event_set_active(&occupancy_event);
}

static void write_attribute(uint8_t endpoint, EmberAfClusterId cluster, EmberAfAttributeId attribute,
                            void *value, EmberAfAttributeType type)
{
  emberAfWriteServerAttribute(endpoint, cluster, attribute, (uint8_t *)value, type);
}

static void write_analog_input(uint8_t endpoint, float value)
{
  write_attribute(endpoint, CLUSTER_ANALOG_INPUT, ATTRIBUTE_PRESENT_VALUE, &value, ZCL_FLOAT_SINGLE_ATTRIBUTE_TYPE);
}

static void show_joined(void)
{
  sl_zigbee_event_set_inactive(&join_led_event);
  sl_led_turn_on(&sl_led_led0);
  sl_zigbee_event_set_delay_ms(&joined_led_off_event, JOINED_LED_ON_MS);
}

static bool is_joined(void)
{
  return emberAfNetworkState() == EMBER_JOINED_NETWORK;
}
