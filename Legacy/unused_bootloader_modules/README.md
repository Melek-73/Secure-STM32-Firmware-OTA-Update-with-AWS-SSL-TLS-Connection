These original modules are retained for reference but are intentionally outside the STM32CubeIDE `Src` build path for the FOTA bootloader:

- `flash_driver.c`: older application-sector-only Flash driver; FOTA now uses the dedicated transactional `fota_storage.c` implementation for Sectors 2, 3 and 4.
- `esp32_lib.c`: previous blocking AT setup path; FOTA now uses `esp32_client.c`.
- `adc.c` and `bsp.c`: unrelated to the bootloader update path.

Do not move these files back into `Src` unless they are needed and their Flash restrictions are reconciled with the new storage manager.
