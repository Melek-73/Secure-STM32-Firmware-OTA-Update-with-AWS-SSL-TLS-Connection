# Secure STM32F429 Firmware Update (FOTA) over HTTPS with GitHub Releases

Firmware-over-the-air (FOTA) update system for the **STM32F429** microcontroller. An **ESP32** (running ESP-AT firmware) handles Wi-Fi and TLS, downloads the new firmware from a **GitHub Release**, and streams it to a custom **STM32 bootloader** over UART. The bootloader verifies the image, installs it with a backup of the previous version, and **automatically rolls back** if the new application does not confirm itself.

## Architecture

![FOTA Architecture: STM32F429 + ESP32](docs/fota_architecture.png)

## Features

- **HTTPS / TLS 1.2 download** from GitHub Releases through an ESP32 acting as the network modem (AT commands).
- **Dynamic redirect handling**: follows the GitHub `302` redirect to `release-assets.githubusercontent.com`, accepts HTTPS only and restricts the redirect host. Signed URLs are never hardcoded.
- **Streaming HTTP parser** on the STM32, fed by UART interrupts and circular buffers (`+IPD` frames).
- **Manifest + CRC-32 verification** before any flash sector is erased.
- **Backup of the current application** (Sector 3) before every update.
- **Trial boot with a window watchdog (WWDG)**: the new application must confirm itself, otherwise the bootloader restores the backup.
- **Power-failure tolerant**: an interrupted update leaves a `READY` or `TRIAL` state in the metadata, and the next boot restores the previous application.

## How it works

1. The bootloader starts, joins Wi-Fi through the ESP32 and opens a TLS connection to `github.com`.
2. It downloads `firmware-update-app.manifest` (size + CRC-32), then `firmware-update-app.bin`, following the GitHub redirect each time.
3. The binary is received into a 16 KiB RAM buffer. Size, vector table and CRC-32 are checked **before any flash erase**.
4. The old application (Sector 2) is copied to Sector 3 and its backup CRC is verified.
5. Metadata is written to Sector 4, then Sector 2 is erased and programmed with the new image, and the flash content is verified.
6. Metadata is set to `TRIAL`, the WWDG is started, and the bootloader jumps to the new application.
7. The application runs its self-tests and calls `fota_app_confirm()`:
   - **Tests pass** → state becomes `CONFIRMED`, the new application stays active.
   - **Tests fail or timeout** → the WWDG resets the MCU, the bootloader sees `TRIAL` and restores the backup (`ROLLED_BACK`).

## UART communication between the ESP32 and the STM32

The STM32 never speaks TLS or Wi-Fi itself. The ESP32, running **ESP-AT** firmware, is a network modem: the STM32 sends **AT commands** over UART, and the ESP32 answers with status text and with the downloaded HTTP data. TLS 1.2 terminates inside the ESP32, so the UART link carries plain HTTP data.

### Physical link

| Parameter | Value |
|---|---|
| Baud rate | 115200, 8 data bits, no parity, 1 stop bit (8N1) |
| Wiring | TX and RX crossed (STM32 TX to ESP32 RX, STM32 RX to ESP32 TX), common GND |
| Voltage | 3.3 V logic |

The driver supports two STM32 UARTs, selected by the `ESP32_PORT` macro in `Inc/esp32_lib.h`:

| Port | Peripheral | Pins | Role |
|---|---|---|---|
| `DEBUG_PORT` | **USART1** | `PA9` (TX), `PA10` (RX), AF7 | **Currently used for the ESP32 link** (`ESP32_PORT` is set to `DEBUG_PORT`, with the ESP32 reached through a PC / USB-serial bridge) |
| `SLAVE_DEV_PORT` | **USART6** | `PC6` (TX), `PC7` (RX), AF8, internal pull-ups | Direct ESP32 wiring, as shown in the architecture diagram. Initialised by `slave_dev_uart_init()` |

To wire the ESP32 directly to USART6, as in the diagram, connect `PC6` to the ESP32 RX pin and `PC7` to the ESP32 TX pin, call `slave_dev_uart_init()` in `main()`, and set `ESP32_PORT` to `SLAVE_DEV_PORT`. On the ESP32 side, ESP-AT uses its own AT UART pins (commonly GPIO17 as TX and GPIO16 as RX at 115200 baud on the ESP32 default build; check the documentation of your ESP-AT version).

### Interrupt-driven receive and transmit

Both directions use interrupts and circular (ring) buffers, so no byte is lost while the CPU is busy parsing, programming flash or computing the CRC.

- **RX**: the UART RXNE interrupt (`USART1` or `USART6`, depending on the selected port) pushes each incoming byte into an 8 KiB ring buffer. The main code reads from it with `buffer_read()` and `buffer_peak()`. If the buffer ever fills up, an overflow flag is raised and the current operation fails instead of silently corrupting data.
- **TX**: `buffer_send_string()` queues bytes into a TX ring buffer and enables the TXE interrupt, which drains the buffer in the background.
- **Helpers**: `buffer_clear()` flushes stale data before each command, and `is_response()` / `wait_any()` search the incoming stream for expected replies (`OK`, `ERROR`, `FAIL`, `>`, `SEND OK`) with a timeout.

### Command sequence

The bootloader drives the ESP32 with this exact sequence (`Src/esp32_client.c`):

| Step | STM32 sends | Waits for |
|---|---|---|
| Test link | `AT` | `OK` |
| Disable echo | `ATE0` | `OK` |
| Station mode | `AT+CWMODE=1` | `OK` |
| Single connection | `AT+CIPMUX=0` | `OK` |
| Short `+IPD` header | `AT+CIPDINFO=0` | `OK` |
| Join Wi-Fi | `AT+CWJAP="<ssid>","<password>"` | `WIFI GOT IP`, then `OK` |
| Open TLS connection | `AT+CIPSTART="SSL","<host>",443` | `OK` |
| Announce request size | `AT+CIPSEND=<length>` | `>` prompt |
| Send HTTP `GET` request | raw request bytes | `SEND OK` |
| Close connection | `AT+CIPCLOSE` | |

The sequence runs twice per file: once for `github.com`, whose answer is a `302` redirect, and once for `release-assets.githubusercontent.com`, which returns the actual file. This is done for both the manifest and the firmware binary.

### Receiving the data: `+IPD` framing

With `AT+CIPDINFO=0`, the ESP32 delivers downloaded bytes in frames of this form:

```text
+IPD,<length>:<length bytes of payload>
```

The payload is raw binary, and several frames can arrive back to back, interleaved with AT status text. The STM32 parser (`ipd_get_byte()`) is a small state machine:

1. Scan the stream for the prefix `+IPD,`.
2. Read the decimal length until the `:` separator and validate it (digits only, non-zero, at most 65535).
3. Return exactly `<length>` payload bytes to the caller one at a time, without interpreting them, so binary data that happens to contain `+IPD,` or other text cannot confuse the parser.
4. When the frame is finished, go back to scanning for the next prefix, skipping any AT text in between.

On top of this byte stream, the HTTP layer reads the full response header across frames (up to 8 KiB), checks the status code, extracts `Location:` for redirects or `Content-Length` for the final answer, and then copies the body byte for byte into the 16 KiB RAM buffer. Chunked transfer encoding is rejected on purpose.

### Timeouts and error handling

- Every wait has a timeout from `Inc/fota_config.h` (AT replies, Wi-Fi join, TLS handshake, HTTP data, send).
- Ring-buffer overflow aborts the transfer.
- During a trial boot, the parser also refreshes the watchdog while waiting for data.
- Any failure happens **before** flash is touched, so the existing application stays intact and is booted normally.

## Flash memory map (STM32F429ZITx)

| Sector | Address | Size | Use |
|---|---|---|---|
| 0–1 | `0x0800 0000` | 32 KiB | Bootloader |
| 2 | `0x0800 8000` | 16 KiB | New / active application |
| 3 | `0x0800 C000` | 16 KiB | Backup of the previous application |
| 4 | `0x0801 0000` | 64 KiB | FOTA metadata (state record uses the first 28 bytes) |

> Do not use Sectors 3 or 4 for anything else. The bootloader erases them during an update.

Metadata states are one-way flash transitions: `READY` → `TRIAL` → `CONFIRMED` or `ROLLED_BACK`.

## Hardware

- STM32F429 board (STM32F429I-DISCO or any STM32F429ZITx board)
- ESP32 module flashed with **ESP-AT** firmware
- UART link between the two (see [UART communication](#uart-communication-between-the-esp32-and-the-stm32))

## Repository structure

```
.
├── Src/, Inc/                  Bootloader sources and headers
│   ├── main.c                  Entry point
│   ├── fota_processor.c        Update orchestration and boot decision
│   ├── esp32_client.c          ESP-AT client: Wi-Fi, TLS, redirect, HTTP parsing
│   ├── fota_storage.c          Flash backup, restore and metadata handling
│   ├── fota_crc32.c            CRC-32
│   ├── uart.c, circular_buffer.c   Interrupt-driven UART and ring buffers
│   └── fota_config.h           All user configuration (Wi-Fi, release URL, memory map)
├── Application_Integration/    Files to add to the user application
│   ├── STM32F429ZITX_APP.ld    Linker script (application at 0x08008000)
│   └── fota_app_confirm.c      Confirmation and watchdog refresh helpers
├── tools/
│   ├── create_manifest.py      Generates the .manifest file for a release
│   └── calc_crc32.py           CRC-32 helper
├── Legacy/                     Unused modules kept for reference
├── docs/                       Architecture diagram
└── README_FOTA_IMPLEMENTATION.md   Detailed implementation notes
```

## Getting started

### 1. Configure

Edit `Inc/fota_config.h`:

```c
#define FOTA_WIFI_SSID      "YOUR_WIFI_SSID"
#define FOTA_WIFI_PASSWORD  "YOUR_WIFI_PASSWORD"
#define FOTA_GITHUB_PATH    "/<user>/<repo>/releases/download/<tag>/firmware-update-app.bin"
#define FOTA_MANIFEST_PATH  "/<user>/<repo>/releases/download/<tag>/firmware-update-app.manifest"
```

Keep real credentials local and never commit them. Update both paths each time you publish a new release tag.

### 2. Build and flash the bootloader

Open the project in **STM32CubeIDE**, build it, and flash it at `0x08000000` using `STM32F429ZITX_FLASH.ld`.

### 3. Prepare your application

Your application must:

- link with `Application_Integration/STM32F429ZITX_APP.ld` (origin `0x08008000`, max 16 KiB),
- set its vector table offset (`VECT_TAB_OFFSET = 0x00008000U`, or `SCB->VTOR = 0x08008000`),
- include `fota_app_confirm.c` / `fota_app_confirm.h`,
- refresh the watchdog early and regularly during trial, then confirm after its self-tests:

```c
fota_app_watchdog_refresh();          /* first thing in SystemInit() */

while (!application_self_tests_passed()) {
    fota_app_watchdog_refresh();      /* at least every 10 ms */
    application_startup_step();
}

if (fota_app_confirm() != 0) {
    /* Not confirmed: let the WWDG reset the MCU and trigger rollback */
}
```

### 4. Publish a release

```powershell
python tools/create_manifest.py path\to\firmware-update-app.bin
```

This produces `firmware-update-app.manifest`:

```text
FOTA-MANIFEST-1
size=12345
crc32=0123ABCD
```

Create a GitHub Release and upload **both** `firmware-update-app.bin` and `firmware-update-app.manifest`.

### 5. Trigger an update

`FOTA_AUTO_UPDATE_ON_BOOT` is enabled: a blank metadata sector starts a download on boot. After a `CONFIRMED` or `ROLLED_BACK` state no further download happens. To request a new update, erase **Sector 4 only** with STM32CubeProgrammer and reset the board. Do not erase Sectors 0–3.

## Testing recommendations

Test in this order, and keep an external backup of your working firmware:

1. `AT` response, Wi-Fi join and TLS connection to GitHub.
2. Manifest `302` response and extracted redirect host/path.
3. Manifest parsing, then firmware download length and CRC.
4. A deliberately wrong manifest CRC must prevent every flash erase.
5. A correct manifest installs and boots the new image.
6. Rollback with a test application that never calls `fota_app_confirm()`.
7. Power interruption during update, only after the steps above pass.

## Security notes

- The link is protected by TLS, but **CRC-32 only detects accidental corruption; it is not a signature.** An attacker able to replace both release assets could also replace the CRC.
- For production use, add a signed manifest or image with public-key verification (for example ECDSA or Ed25519) in the bootloader, and consider rollback protection with version counters.
- The redirect host is restricted and only HTTPS redirects are accepted. Chunked transfer encoding is rejected on purpose.

## Limitations

- Application size is limited to 16 KiB (one flash sector).
- Single-bank update flow: the backup and metadata sectors are dedicated.
- The project depends on ESP-AT firmware behavior (`+IPD` framing, TLS support).

## Tech stack

STM32F429 (Cortex-M4) · C · STM32CubeIDE / GNU Arm toolchain · ESP32 with ESP-AT · HTTPS / TLS 1.2 · GitHub Releases · Python (tooling)

## License

Add your license here (for example MIT).

## Author

[Melek-73](https://github.com/Melek-73)
