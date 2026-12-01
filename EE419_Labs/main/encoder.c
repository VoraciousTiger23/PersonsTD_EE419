#include "encoder.h"

#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "clrGen.h"

static const char *TAG = "encoder";

#define ENCODER_I2C_PORT I2C_NUM_0
#define ENCODER_SDA_GPIO 3
#define ENCODER_SCL_GPIO 4
#define ENCODER_I2C_POWER_GPIO 7
#define ENCODER_POLL_MS 20

#define SEESAW_STATUS_BASE 0x00
#define SEESAW_STATUS_HW_ID 0x01
#define SEESAW_ENCODER_BASE 0x11
#define SEESAW_ENCODER_DELTA 0x40

static uint8_t s_addresses[ENCODER_COUNT];
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_encoders[ENCODER_COUNT];
static int32_t s_values[ENCODER_COUNT];
static bool s_encoder_present[ENCODER_COUNT];

static esp_err_t seesaw_read(i2c_master_dev_handle_t dev,
                             uint8_t module, uint8_t function,
                             uint8_t *data, size_t length)
{
    const uint8_t register_address[2] = {module, function};
    esp_err_t err = i2c_master_transmit(dev, register_address,
                                        sizeof(register_address), 100);
    if (err != ESP_OK) {
        return err;
    }

    esp_rom_delay_us(500);
    return i2c_master_receive(dev, data, length, 100);
}

static esp_err_t encoder_read_delta(size_t index, int32_t *delta)
{
    uint8_t raw[4];
    esp_err_t err = seesaw_read(s_encoders[index], SEESAW_ENCODER_BASE,
                                SEESAW_ENCODER_DELTA,
                                raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }

    int32_t value = ((int32_t)raw[0] << 24) |
                    ((int32_t)raw[1] << 16) |
                    ((int32_t)raw[2] << 8) |
                    (int32_t)raw[3];
    *delta = value;
    return ESP_OK;
}

static void encoder_task(void *arg)
{
    (void)arg;

    for (;;) {
        for (size_t i = 0; i < ENCODER_COUNT; ++i) {
            if (!s_encoder_present[i]) {
                continue;
            }

            int32_t delta = 0;
            esp_err_t err = encoder_read_delta(i, &delta);

            if (err == ESP_OK) {
                if (delta > 0) {
                    s_values[i] = (s_values[i] == 9) ? 0 : s_values[i] + 1;
                    clrGen_update_digit(i, s_values[i]);
                } else if (delta < 0) {
                    s_values[i] = (s_values[i] == 0) ? 9 : s_values[i] - 1;
                    clrGen_update_digit(i, s_values[i]);
                }
            } else {
                ESP_LOGW(TAG, "Encoder %u read failed: %s",
                         (unsigned)i, esp_err_to_name(err));
            }
        }

        vTaskDelay(pdMS_TO_TICKS(ENCODER_POLL_MS));
    }
}

esp_err_t encoder_init(void)
{
    gpio_reset_pin((gpio_num_t)ENCODER_I2C_POWER_GPIO);
    gpio_set_direction((gpio_num_t)ENCODER_I2C_POWER_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)ENCODER_I2C_POWER_GPIO, 1);
    ESP_LOGI(TAG, "Enabled I2C/STEMMA power on GPIO%d",
             ENCODER_I2C_POWER_GPIO);
    vTaskDelay(pdMS_TO_TICKS(100));

    i2c_master_bus_config_t bus_config = {
        .i2c_port = ENCODER_I2C_PORT,
        .sda_io_num = ENCODER_SDA_GPIO,
        .scl_io_num = ENCODER_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = 1,
        },
    };

    esp_err_t err = i2c_new_master_bus(&bus_config, &s_i2c_bus);
    if (err != ESP_OK) {
        return err;
    }

    memset(s_encoder_present, 0, sizeof(s_encoder_present));
    memset(s_addresses, 0, sizeof(s_addresses));

    for (uint8_t addr = 0x36; addr <= 0x3A; ++addr) {
        esp_err_t probe_err = i2c_master_probe(s_i2c_bus, addr, 1000);
        ESP_LOGI(TAG, "Probe 0x%02X -> %s", addr, esp_err_to_name(probe_err));

        if (probe_err != ESP_OK) {
            continue;
        }

        size_t display_index;
        switch (addr) {
            case 0x37:
                display_index = 0; /* left */
                break;
            case 0x3A:
                display_index = 1; /* middle */
                break;
            case 0x38:
                display_index = 2; /* right */
                break;
            default:
                continue;
        }

        s_addresses[display_index] = addr;
    }

    for (size_t i = 0; i < ENCODER_COUNT; ++i) {
        if (s_addresses[i] == 0) {
            continue;
        }

        i2c_device_config_t device_config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = s_addresses[i],
            .scl_speed_hz = 100000,
        };

        err = i2c_master_bus_add_device(s_i2c_bus, &device_config, &s_encoders[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Could not configure encoder address 0x%02X", s_addresses[i]);
            continue;
        }

        err = i2c_master_probe(s_i2c_bus, s_addresses[i], 5000);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Encoder address 0x%02X not detected", s_addresses[i]);
            continue;
        }

        s_encoder_present[i] = true;

        uint8_t hw_id = 0;
        err = seesaw_read(s_encoders[i], SEESAW_STATUS_BASE,
                          SEESAW_STATUS_HW_ID, &hw_id, 1);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Could not read encoder 0x%02X HW ID", s_addresses[i]);
        } else {
            ESP_LOGI(TAG, "Encoder 0x%02X ready (seesaw HW ID 0x%02X)",
                     s_addresses[i], hw_id);
        }
    }

    for (size_t i = 0; i < ENCODER_COUNT; ++i) {
        s_values[i] = 0;
    }
    ESP_LOGI(TAG, "Initial values = %ld %ld %ld",
             (long)s_values[0], (long)s_values[1], (long)s_values[2]);
    clrGen_set_values(s_values);

    BaseType_t result = xTaskCreatePinnedToCore(
        encoder_task, "encoder_poll", 4096, NULL, 4, NULL, 1);
    if (result != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "I2C encoders initialized on SDA=GPIO%d SCL=GPIO%d",
             ENCODER_SDA_GPIO, ENCODER_SCL_GPIO);
    return ESP_OK;
}
