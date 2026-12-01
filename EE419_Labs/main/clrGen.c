#include "clrGen.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "clrGen";

/* Adafruit 3.5-inch 480x320 HX8357D FeatherWing wiring.
 * ESP32-S3 GPIO mapping provided by the PCB connections.
 */
#define CLRGEN_TFT_HOST  SPI2_HOST
#define CLRGEN_TFT_SCK   ((gpio_num_t)36)
#define CLRGEN_TFT_MOSI  ((gpio_num_t)35)
#define CLRGEN_TFT_MISO  GPIO_NUM_NC
#define CLRGEN_TFT_CS    ((gpio_num_t)9)
#define CLRGEN_TFT_DC    ((gpio_num_t)10)
#define CLRGEN_TFT_RST   ((gpio_num_t)6)
#define CLRGEN_TFT_BL    ((gpio_num_t)5)

#define CLRGEN_WIDTH     480
#define CLRGEN_HEIGHT    320

#define HX8357_SWRESET   0x01
#define HX8357_SLPOUT    0x11
#define HX8357_INVON     0x21
#define HX8357_DISPON    0x29
#define HX8357_CASET     0x2A
#define HX8357_PASET     0x2B
#define HX8357_RAMWR     0x2C
#define HX8357_MADCTL    0x36
#define HX8357_COLMOD    0x3A

static spi_device_handle_t s_tft;

static void write_cmd(uint8_t cmd)
{
    gpio_set_level(CLRGEN_TFT_DC, 0);
    spi_transaction_t tx = { .length = 8, .tx_buffer = &cmd };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_tft, &tx));
}

static void write_data(const uint8_t *data, size_t len)
{
    if (len == 0) {
        return;
    }
    gpio_set_level(CLRGEN_TFT_DC, 1);
    spi_transaction_t tx = { .length = len * 8, .tx_buffer = data };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_tft, &tx));
}

static void set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint8_t ca[] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
    uint8_t pa[] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
    write_cmd(HX8357_CASET); write_data(ca, sizeof(ca));
    write_cmd(HX8357_PASET); write_data(pa, sizeof(pa));
    write_cmd(HX8357_RAMWR);
}

static void tft_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    set_window(x, y, x + w - 1, y + h - 1);

    uint8_t line[CLRGEN_WIDTH * 2];
    for (uint16_t i = 0; i < w; ++i) {
        line[i * 2] = (uint8_t)(color >> 8);
        line[i * 2 + 1] = (uint8_t)(color & 0xFF);
    }

    gpio_set_level(CLRGEN_TFT_DC, 1);
    for (uint16_t row = 0; row < h; ++row) {
        spi_transaction_t tx = { .length = w * 16, .tx_buffer = line };
        ESP_ERROR_CHECK(spi_device_polling_transmit(s_tft, &tx));
    }
}

static void tft_init(void)
{
    ESP_LOGI(TAG, "Starting TFT init");

    if (CLRGEN_TFT_BL >= 0) {
        gpio_reset_pin(CLRGEN_TFT_BL);
        gpio_set_direction(CLRGEN_TFT_BL, GPIO_MODE_OUTPUT);
        gpio_set_level(CLRGEN_TFT_BL, 1);
    }

    if (CLRGEN_TFT_RST >= 0) {
        gpio_reset_pin(CLRGEN_TFT_RST);
        gpio_set_direction(CLRGEN_TFT_RST, GPIO_MODE_OUTPUT);
        gpio_set_level(CLRGEN_TFT_RST, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(CLRGEN_TFT_RST, 1);
        vTaskDelay(pdMS_TO_TICKS(120));
    }

    gpio_reset_pin(CLRGEN_TFT_DC);
    gpio_set_direction(CLRGEN_TFT_DC, GPIO_MODE_OUTPUT);

    spi_bus_config_t bus = {
        .mosi_io_num = CLRGEN_TFT_MOSI,
        .miso_io_num = CLRGEN_TFT_MISO,
        .sclk_io_num = CLRGEN_TFT_SCK,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(CLRGEN_TFT_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 40 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = CLRGEN_TFT_CS,
        .queue_size = 4,
        .cs_ena_posttrans = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(CLRGEN_TFT_HOST, &dev, &s_tft));

    ESP_LOGI(TAG, "TFT pins: SCK=%d MOSI=%d CS=%d DC=%d RST=%d BL=%d",
             (int)CLRGEN_TFT_SCK, (int)CLRGEN_TFT_MOSI,
             (int)CLRGEN_TFT_CS, (int)CLRGEN_TFT_DC,
             (int)CLRGEN_TFT_RST, (int)CLRGEN_TFT_BL);

    write_cmd(HX8357_SWRESET); vTaskDelay(pdMS_TO_TICKS(50));
    write_cmd(HX8357_SLPOUT); vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t madctl = 0xE0;
    write_cmd(HX8357_MADCTL); write_data(&madctl, 1);
    uint8_t colmod = 0x55;
    write_cmd(HX8357_COLMOD); write_data(&colmod, 1);
    write_cmd(HX8357_INVON);
    write_cmd(HX8357_DISPON);
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_LOGI(TAG, "Finished TFT init");
}

static uint8_t digit_pixels(char digit, uint8_t column)
{
    static const uint8_t digits[10][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E},
        {0x00, 0x42, 0x7F, 0x40, 0x00},
        {0x42, 0x61, 0x51, 0x49, 0x46},
        {0x22, 0x41, 0x49, 0x49, 0x36},
        {0x18, 0x14, 0x12, 0x7F, 0x10},
        {0x27, 0x45, 0x45, 0x45, 0x39},
        {0x3C, 0x4A, 0x49, 0x49, 0x30},
        {0x01, 0x71, 0x09, 0x05, 0x03},
        {0x36, 0x49, 0x49, 0x49, 0x36},
        {0x06, 0x49, 0x49, 0x29, 0x1E},
    };

    if (digit < '0' || digit > '9') {
        return 0;
    }
    return digits[digit - '0'][column];
}

static void draw_digit(uint16_t center_x, uint16_t center_y,
                       char digit, uint16_t fg, uint16_t bg)
{
    const uint8_t scale = 8;
    const uint16_t digit_width = 5 * scale;
    const uint16_t digit_height = 7 * scale;
    const uint16_t x = center_x - digit_width / 2;
    const uint16_t y = center_y - digit_height / 2;

    for (uint8_t column = 0; column < 5; ++column) {
        uint8_t pixels = digit_pixels(digit, column);
        for (uint8_t row = 0; row < 7; ++row) {
            uint16_t color = (pixels & (1u << row)) ? fg : bg;
            tft_fill_rect(x + column * scale,
                          y + row * scale,
                          scale, scale, color);
        }
    }
}

static uint16_t text_color(unsigned int value)
{
    switch (value) {
        case 1:  /* brown */
        case 2:  /* red */
        case 6:  /* blue */
        case 7:  /* violet */
        case 9:  /* black */
            return 0xFFFF;
        default: /* white, orange, yellow, green, gray */
            return 0x0000;
    }
}

static uint16_t color_rgb565(unsigned int value)
{
    switch (value) {
        case 0: return 0xFFFF; // white
        case 1: return 0xA145; // brown
        case 2: return 0xFFE0; // red
        case 3: return 0xFBE0; // orange
        case 4: return 0xF800; // yellow
        case 5: return 0x781F; // green
        case 6: return 0x001F; // blue
        case 7: return 0x07E0; // violet
        case 8: return 0x8410; // gray
        case 9: return 0x0000; // black
        default: return 0x0000;
    }
}

static int32_t s_target_values[3] = {0, 0, 0};
static int32_t s_player_values[3] = {0, 0, 0};

void clrGen_init(void)
{
    ESP_LOGI(TAG, "*** clrGen_init() called ***");
    tft_init();

    for (int i = 0; i < 3; ++i) {
        s_target_values[i] = (int32_t)(esp_random() % 10);
        s_player_values[i] = 0;
    }

    ESP_LOGI(TAG, "Generated target bands: %ld, %ld, %ld",
             (long)s_target_values[0],
             (long)s_target_values[1],
             (long)s_target_values[2]);
    clrGen_set_values(s_player_values);
}

static bool game_won(void)
{
    for (int i = 0; i < 3; ++i) {
        if (s_player_values[i] != s_target_values[i]) {
            return false;
        }
    }
    return true;
}

void clrGen_set_values(const int32_t values[3])
{
    const uint16_t third = CLRGEN_WIDTH / 3;

    for (int i = 0; i < 3; ++i) {
        int32_t player = values[i];
        if (player < 0) {
            player = 0;
        } else if (player > 9) {
            player = 9;
        }
        s_player_values[i] = player;

        uint16_t x = i * third;
        uint16_t bg = color_rgb565((unsigned int)s_target_values[i]);

        tft_fill_rect(x, 0, third, CLRGEN_HEIGHT, bg);

        char digit = (char)('0' + player);
        draw_digit(x + third / 2,
                   CLRGEN_HEIGHT / 2,
                   digit,
                   text_color((unsigned int)s_target_values[i]),
                   bg);
    }

    if (game_won()) {
        ESP_LOGI(TAG, "GAME WON");
    }
}

void clrGen_get_values(int32_t values[3])
{
    memcpy(values, s_player_values, sizeof(s_player_values));
}

void clrGen_update_digit(size_t index, int32_t value)
{
    if (index >= 3) {
        return;
    }

    if (value < 0) {
        value = 0;
    } else if (value > 9) {
        value = 9;
    }

    s_player_values[index] = value;

    const uint16_t third = CLRGEN_WIDTH / 3;
    const uint16_t x = (uint16_t)index * third;
    const uint16_t bg = color_rgb565((unsigned int)s_target_values[index]);

    tft_fill_rect(x, 0, third, CLRGEN_HEIGHT, bg);

    char digit = (char)('0' + value);
    draw_digit(x + third / 2,
               CLRGEN_HEIGHT / 2,
               digit,
               text_color((unsigned int)s_target_values[index]),
               bg);

    if (game_won()) {
        ESP_LOGI(TAG, "GAME WON");
    }
}
