# EE419 Labs Source Roadmap

**Date:** 2026-12-07  
**Workspace:** EE419_Labs

This roadmap summarizes the role of each C source file in the project and briefly explains why its major functions exist. It is intended as a navigation and maintenance guide rather than a restatement of the chat history.

## Project flow

The application starts in `main/main.c`, initializes the TFT and rotary encoders, starts Wi-Fi configuration, and then keeps the application alive. The main feature flow is:

1. `main.c` initializes NVS and application subsystems.
2. `clrGen.c` generates the three target resistor colors and drives the TFT display.
3. `encoder.c` reads the rotary encoders and updates one displayed digit at a time.
4. `WiFi_Connect.c` connects to saved Wi-Fi or starts a setup access point.
5. `MQTT_broker.c` optionally receives remote target settings and publishes status over MQTT.
6. The `components/pn532` files provide reusable NFC reader support for the PN532, transports, and NTAG memory operations.

---

## Main application sources

### `main/main.c`

Application entry point and top-level startup sequence.

- `app_main()` — Initializes NVS, the game display, encoders, network interface, default event loop, Wi-Fi, and Wi-Fi setup logic. NVS is initialized before use because saved credentials and system settings may be stored there. An infinite delay loop keeps the ESP-IDF application task alive while hardware tasks run independently.

### `main/clrGen.c`

Owns the HX8357D TFT display, resistor-color conversion, player digits, win detection, and win screen.

- `write_cmd()` — Sends an HX8357 command with the display DC line low; this distinguishes controller commands from pixel data.
- `write_data()` — Sends command parameters or pixel data with the DC line high.
- `set_window()` — Selects the rectangular display region that subsequent pixel writes will update.
- `tft_fill_rect()` — Fills a rectangular area with an RGB565 color. It is the primitive used for background bands and large display areas.
- `tft_init()` — Configures TFT GPIOs, SPI, reset timing, display mode, and color format. A dedicated setup function keeps controller-specific details isolated from game logic.
- `digit_pixels()` — Returns bitmap rows for digits `0`-`9`, allowing text to be drawn without a font library.
- `draw_digit()` — Renders a centered digit using foreground and background RGB565 colors. It also supports independent updates of the left, middle, and right bands.
- `text_color()` — Chooses white or black digits based on each target band so the numbers remain readable.
- `color_rgb565()` — Converts resistor color indices `0`-`9` into RGB565 values.
- `clrGen_init()` — Initializes the display, randomly generates three target colors, resets player values, and performs the initial draw.
- `game_won()` — Checks whether all three player values equal all three target values.
- `clrGen_set_values()` — Redraws all three bands from a value array and starts the persistent win screen when all values match.
- `clrGen_get_values()` — Copies the current player values for other modules that need display state.
- `clrGen_update_digit()` — Updates only one band after encoder movement, avoiding unnecessary redraws of the whole display.
- `letter_pixels()` — Supplies 5x7 bitmap patterns for letters used in the win message.
- `draw_win_screen()` — Clears the display and draws `YOU WIN` once; the win state prevents later encoder redraws.

### `main/encoder.c`

Handles the three Seesaw rotary encoders over I2C and translates encoder movement into digits `0`-`9`.

- `seesaw_read()` — Performs an I2C register write followed by a receive operation for Seesaw status or encoder registers.
- `encoder_read_delta()` — Reads and decodes the signed 32-bit encoder movement counter.
- `encoder_task()` — Polls every encoder every 20 ms, applies wraparound `0`-`9` movement, and sends changed values to `clrGen_update_digit()`.
- `encoder_init()` — Enables encoder power, initializes the I2C master bus, probes known addresses, maps addresses to left/middle/right positions, initializes detected devices, initializes display values, and starts the polling task on Core 1.

### `main/WiFi_Connect.c`

Provides saved Wi-Fi connection support and a fallback setup access point with an HTTP configuration page.

- `ensure_default_wifi_netifs()` — Creates station and access-point network interfaces once, preventing duplicate setup.
- `clear_saved_creds_from_nvs()` — Removes saved SSID and password values from NVS.
- `start_setup_ap()` — Starts open access point `S3_Setup` and registers the setup web endpoints.
- `wifi_event_handler()` — Handles retries, connection failures, setup-mode fallback, and acquisition of an IP address.
- `save_creds_to_nvs()` — Stores an SSID and password in NVS.
- `read_creds_from_nvs()` — Retrieves previously stored Wi-Fi credentials.
- `extract_form_value()` — Parses URL-encoded form fields submitted by the setup page.
- `root_handler()` — Sends the Wi-Fi setup HTML form.
- `reset_handler()` — Disconnects Wi-Fi, clears saved credentials, and restarts setup mode.
- `save_handler()` — Validates and stores submitted credentials, then reboots the ESP32.
- `connect_to_saved_wifi()` — Loads saved credentials and starts station mode, or opens setup mode if no credentials exist.
- `WiFi_Connect()` — Registers Wi-Fi/IP event handlers and begins the connect or setup process.

### `main/MQTT_broker.c`

Uses MQTT over mutual-TLS to register the device, receive target configuration, and publish target detection status.

- `MQTT_broker_publish_status()` — Publishes `targetFound` as JSON to the device status topic.
- `find_json_field()` — Finds configuration fields in multiple JSON layouts, including direct values and nested state/desired objects.
- `parse_target_tag()` — Parses remote NFC-tag and bit-position settings, validates them, and forwards them to RFID functions.
- `mqtt_event_handler()` — Handles connection, command subscription, registration, incoming commands, and MQTT errors.
- `resolve_host_and_connect()` — Initializes mDNS, loads the broker certificate and client certificates, configures MQTT/TLS, and starts the client.
- `MQTT_broker_init()` — Public entry point that starts the broker connection setup.

---

## PN532 NFC component sources

### `components/pn532/src/pn532.c`

Contains high-level PN532 and NTAG protocol operations built on the transport-independent I/O handle.

- `pn532_get_firmware_version()` — Verifies PN532 communication and reports the controller firmware version.
- `pn532_set_passive_activation_retries()` — Configures passive target detection retries.
- `pn532_read_passive_target_id()` — Detects an ISO14443A card and extracts its UID and UID length.
- `pn532_in_data_exchange()` — Exchanges APDU/application data with an in-listed NFC target.
- `pn532_in_list_passive_target()` — Places a detected passive target in the PN532 in-list for subsequent operations.
- `ntag2xx_get_model()` — Reads configuration memory and identifies NTAG213, NTAG215, or NTAG216 variants.
- `ntag2xx_authenticate()` — Sends a MIFARE authentication command.
- `ntag2xx_read_page()` — Reads one or more bytes from an NTAG memory page with bounds and status checks.
- `ntag2xx_write_page()` — Writes a four-byte NTAG page after validating the page range.

These functions isolate card behavior from the physical bus. The transport layer is responsible only for sending frames and reading responses.

### `components/pn532/src/pn532_driver.c`

Provides the common PN532 transport and command protocol implementation shared by I2C, SPI, and HSU.

- `pn532_init()` — Initializes GPIO, optional IRQ handling, reset, transport I/O, SAM configuration, and extra transport setup.
- `pn532_release()` — Releases transport I/O and GPIO resources.
- `pn532_delete_driver()` — Frees transport-specific driver configuration.
- `pn532_reset()` — Hardware-resets the PN532 when a reset pin is available.
- `pn532_write_command()` — Frames a host command with start codes, lengths, direction byte, and checksum.
- `pn532_read_data()` — Reads raw response data through the selected transport and copies it into caller buffers.
- `pn532_wait_ready()` — Waits for the PN532 to signal readiness through IRQ or polling, with timeout support.
- `pn532_SAM_config()` — Configures the Security Access Module and verifies its response.
- `pn532_send_command_wait_ack()` — Sends a command, waits for readiness, and verifies the acknowledgement frame.
- `pn532_read_ack()` — Validates the PN532 acknowledgement frame.

This layer prevents NFC protocol code from depending on I2C, SPI, or UART implementation details.

### `components/pn532/src/pn532_driver_i2c.c`

Implements the PN532 transport using I2C.

- `pn532_new_driver_i2c()` — Creates an I2C transport configuration and assigns the common I/O function pointers.
- `pn532_init_io()` — Creates or adopts an I2C master bus and adds the PN532 at its 7-bit address.
- `pn532_release_io()` — Removes the PN532 I2C device and deletes a bus created by this driver.
- `pn532_is_ready()` / `pn532_read()` — Poll or receive PN532 status/response bytes from I2C.
- `pn532_write()` — Adds PN532 I2C status framing to an outgoing command and transmits it.
- `pn532_release_driver()` — Releases I2C resources and frees the transport configuration.

### `components/pn532/src/pn532_driver_spi.c`

Implements the PN532 transport using SPI.

- `pn532_new_driver_spi()` — Creates an SPI transport configuration and assigns the common I/O function pointers.
- `spi_pre_cb()` / `spi_post_cb()` — Assert and deassert the PN532 chip-select line around SPI transactions.
- `pn532_init_io()` — Initializes the SPI bus and PN532 SPI device.
- `pn532_is_ready()` — Reads the PN532 SPI status byte.
- `pn532_read()` / `pn532_write()` — Send PN532 SPI read/write operations and associated status framing.
- `pn532_release_io()` / `pn532_release_driver()` — Remove the SPI device, free the bus if owned, and release configuration memory.

### `components/pn532/src/pn532_driver_hsu.c`

Implements the PN532 transport using UART/HSU (High Speed UART).

- `pn532_new_driver_hsu()` — Creates the UART transport configuration and assigns common I/O callbacks.
- `pn532_init_io()` — Configures the UART and receives/wakeup parameters.
- `pn532_init_extra()` — Performs HSU-specific wakeup/configuration needed after initialization.
- `pn532_wakeup()` — Resets or wakes the PN532 over UART so it begins accepting HSU frames.
- `pn532_read()` / `pn532_write()` — Receive and transmit framed PN532 bytes over UART.
- `pn532_release_io()` / `pn532_release_driver()` — Release UART resources and transport-specific memory.

### `components/pn532/examples/ntag_read/main/ntag_read.c`

Standalone example program for testing a PN532 and reading NTAG cards.

- `app_main()` — Selects I2C, HSU, or SPI transport, initializes/retries the PN532, obtains firmware information, detects ISO14443A cards, identifies the NTAG model, and reports card UID and page information. This file demonstrates the component API independently of the main EE419 application.

---

## Maintenance roadmap

- Keep display drawing and game state in `clrGen.c`.
- Keep physical encoder discovery and polling in `encoder.c`.
- Keep network credential setup in `WiFi_Connect.c`.
- Keep remote command parsing and certificate-based MQTT setup in `MQTT_broker.c`.
- Keep reusable PN532 protocol code in `pn532.c` and transport-independent framing in `pn532_driver.c`.
- Add new PN532 physical buses through a transport-specific file following the I2C/SPI/HSU callback pattern.
