#include "sensors.h"

#include <math.h>

#include "em_adc.h"
#include "em_cmu.h"
#include "em_gpio.h"
#include "sl_bmp280.h"
#include "sl_i2cspm_instances.h"
#include "sl_si1133.h"
#include "sl_si70xx.h"
#include "sl_sleeptimer.h"
#include "sl_udelay.h"

#define BOARD_CONTROLLER_ADDRESS        (0x48 << 1)
#define BOARD_CONTROLLER_WAKE_PORT      gpioPortD
#define BOARD_CONTROLLER_WAKE_PIN       10
#define BOARD_REG_ENV_SENSORS           0x01
#define BOARD_REG_MIC                   0x02
#define BOARD_REG_CCS811                0x03
#define BOARD_CCS811_ENABLE_AND_WAKE    0x03

#define CCS811_ADDRESS                  (0x5A << 1)
#define CCS811_REG_STATUS               0x00
#define CCS811_REG_MEAS_MODE            0x01
#define CCS811_REG_ALG_RESULT_DATA      0x02
#define CCS811_REG_ENV_DATA             0x05
#define CCS811_REG_HW_ID                0x20
#define CCS811_REG_APP_START            0xF4
#define CCS811_REG_SW_RESET             0xFF
#define CCS811_HW_ID                    0x81
#define CCS811_STATUS_ERROR             0x01
#define CCS811_STATUS_DATA_READY        0x08
#define CCS811_STATUS_FW_MODE           0x80
#define CCS811_DRIVE_MODE_10SEC         0x20
#define CCS811_ECO2_MIN_PPM             400
#define CCS811_ECO2_MAX_PPM             8192
#define CCS811_TVOC_MAX_PPB             1187

#define MIC_SAMPLE_COUNT                1024
#define MIC_FULL_SCALE_TO_SPL_OFFSET_DB 102.0f

static bool si7021_present;
static bool bmp280_present;
static bool si1133_present;
static bool ccs811_present;

static void board_controller_write(uint8_t reg, uint8_t value);
static bool ccs811_init(void);
static bool ccs811_read(uint16_t *eco2_ppm, uint16_t *tvoc_ppb);
static void ccs811_set_environment(int32_t temperature_milli_celsius, uint32_t humidity_milli_percent);
static bool i2c_write(uint16_t address, const uint8_t *data, uint16_t length);
static bool i2c_write_read(uint16_t address, uint8_t reg, uint8_t *data, uint16_t length);
static void mic_init(void);
static float mic_measure_sound_level_db(void);

void sensors_init(void)
{
  GPIO_PinModeSet(BOARD_CONTROLLER_WAKE_PORT, BOARD_CONTROLLER_WAKE_PIN, gpioModeWiredAnd, 1);

  board_controller_write(BOARD_REG_ENV_SENSORS, 0x01);
  board_controller_write(BOARD_REG_MIC, 0x01);
  board_controller_write(BOARD_REG_CCS811, BOARD_CCS811_ENABLE_AND_WAKE);
  sl_sleeptimer_delay_millisecond(100);

  si7021_present = sl_si70xx_init(sl_i2cspm_sensor, SI7021_ADDR) == SL_STATUS_OK;
  bmp280_present = sl_bmp280_init(sl_i2cspm_sensor) == SL_STATUS_OK;
  si1133_present = sl_si1133_init(sl_i2cspm_sensor) == SL_STATUS_OK;
  ccs811_present = ccs811_init();
  mic_init();
}

void sensors_read(sensor_readings_t *readings)
{
  readings->env_valid = si7021_present
                        && sl_si70xx_measure_rh_and_temp(sl_i2cspm_sensor, SI7021_ADDR,
                                                         &readings->humidity_milli_percent,
                                                         &readings->temperature_milli_celsius) == SL_STATUS_OK;

  readings->pressure_valid = bmp280_present
                             && sl_bmp280_measure_pressure(sl_i2cspm_sensor, &readings->pressure_hpa) == SL_STATUS_OK;

  readings->light_valid = si1133_present
                          && sl_si1133_measure_lux_uvi(sl_i2cspm_sensor, &readings->illuminance_lux,
                                                       &readings->uv_index) == SL_STATUS_OK;

  readings->air_valid = false;
  if (ccs811_present) {
    readings->air_valid = ccs811_read(&readings->eco2_ppm, &readings->tvoc_ppb);
    if (readings->air_valid && readings->env_valid) {
      ccs811_set_environment(readings->temperature_milli_celsius, readings->humidity_milli_percent);
    }
  }

  readings->sound_level_db = mic_measure_sound_level_db();
}

static void board_controller_write(uint8_t reg, uint8_t value)
{
  uint8_t payload[2] = { reg, value };

  GPIO_PinOutClear(BOARD_CONTROLLER_WAKE_PORT, BOARD_CONTROLLER_WAKE_PIN);
  sl_udelay_wait(10);
  i2c_write(BOARD_CONTROLLER_ADDRESS, payload, sizeof(payload));
  GPIO_PinOutSet(BOARD_CONTROLLER_WAKE_PORT, BOARD_CONTROLLER_WAKE_PIN);
}

static bool ccs811_init(void)
{
  uint8_t hardware_id = 0;
  uint8_t status = 0;
  uint8_t app_start = CCS811_REG_APP_START;
  uint8_t meas_mode[2] = { CCS811_REG_MEAS_MODE, CCS811_DRIVE_MODE_10SEC };
  uint8_t sw_reset[5] = { CCS811_REG_SW_RESET, 0x11, 0xE5, 0x72, 0x8A };

  i2c_write(CCS811_ADDRESS, sw_reset, sizeof(sw_reset));
  sl_sleeptimer_delay_millisecond(5);
  if (!i2c_write_read(CCS811_ADDRESS, CCS811_REG_HW_ID, &hardware_id, 1) || hardware_id != CCS811_HW_ID) {
    return false;
  }
  i2c_write(CCS811_ADDRESS, &app_start, 1);
  sl_sleeptimer_delay_millisecond(10);
  if (!i2c_write_read(CCS811_ADDRESS, CCS811_REG_STATUS, &status, 1) || !(status & CCS811_STATUS_FW_MODE)) {
    return false;
  }
  return i2c_write(CCS811_ADDRESS, meas_mode, sizeof(meas_mode));
}

static bool ccs811_read(uint16_t *eco2_ppm, uint16_t *tvoc_ppb)
{
  uint8_t result[5];

  if (!i2c_write_read(CCS811_ADDRESS, CCS811_REG_ALG_RESULT_DATA, result, sizeof(result))
      || !(result[4] & CCS811_STATUS_DATA_READY) || (result[4] & CCS811_STATUS_ERROR)) {
    return false;
  }
  *eco2_ppm = (uint16_t)((result[0] << 8) | result[1]);
  *tvoc_ppb = (uint16_t)((result[2] << 8) | result[3]);
  return *eco2_ppm >= CCS811_ECO2_MIN_PPM && *eco2_ppm <= CCS811_ECO2_MAX_PPM && *tvoc_ppb <= CCS811_TVOC_MAX_PPB;
}

static void ccs811_set_environment(int32_t temperature_milli_celsius, uint32_t humidity_milli_percent)
{
  uint16_t humidity = (uint16_t)((humidity_milli_percent * 512) / 1000);
  uint16_t temperature = (uint16_t)(((temperature_milli_celsius + 25000) * 512) / 1000);
  uint8_t payload[5] = { CCS811_REG_ENV_DATA, humidity >> 8, humidity & 0xFF, temperature >> 8, temperature & 0xFF };

  i2c_write(CCS811_ADDRESS, payload, sizeof(payload));
}

static bool i2c_write(uint16_t address, const uint8_t *data, uint16_t length)
{
  I2C_TransferSeq_TypeDef transfer = {
    .addr = address,
    .flags = I2C_FLAG_WRITE,
    .buf = { { .data = (uint8_t *)data, .len = length }, { .data = NULL, .len = 0 } },
  };
  return I2CSPM_Transfer(sl_i2cspm_sensor, &transfer) == i2cTransferDone;
}

static bool i2c_write_read(uint16_t address, uint8_t reg, uint8_t *data, uint16_t length)
{
  I2C_TransferSeq_TypeDef transfer = {
    .addr = address,
    .flags = I2C_FLAG_WRITE_READ,
    .buf = { { .data = &reg, .len = 1 }, { .data = data, .len = length } },
  };
  return I2CSPM_Transfer(sl_i2cspm_sensor, &transfer) == i2cTransferDone;
}

static void mic_init(void)
{
  ADC_Init_TypeDef init = ADC_INIT_DEFAULT;
  ADC_InitSingle_TypeDef single = ADC_INITSINGLE_DEFAULT;

  CMU_ClockEnable(cmuClock_ADC0, true);
  init.prescale = ADC_PrescaleCalc(1000000, 0);
  init.timebase = ADC_TimebaseCalc(0);
  ADC_Init(ADC0, &init);

  single.reference = adcRef2V5;
  single.posSel = adcPosSelAPORT2XCH23;
  single.negSel = adcNegSelVSS;
  single.acqTime = adcAcqTime1;
  ADC_InitSingle(ADC0, &single);
}

static float mic_measure_sound_level_db(void)
{
  static uint16_t samples[MIC_SAMPLE_COUNT];
  float mean = 0.0f;
  float power = 0.0f;

  for (int i = 0; i < MIC_SAMPLE_COUNT; i++) {
    ADC_Start(ADC0, adcStartSingle);
    while (!(ADC0->STATUS & ADC_STATUS_SINGLEDV)) {
    }
    samples[i] = (uint16_t)ADC_DataSingleGet(ADC0);
    mean += samples[i];
  }
  mean /= MIC_SAMPLE_COUNT;

  for (int i = 0; i < MIC_SAMPLE_COUNT; i++) {
    float normalized = ((float)samples[i] - mean) / 2047.5f;
    power += normalized * normalized;
  }
  power /= MIC_SAMPLE_COUNT;
  if (power <= 0.0f) {
    return 0.0f;
  }

  return 10.0f * log10f(power) + MIC_FULL_SCALE_TO_SPL_OFFSET_DB;
}
