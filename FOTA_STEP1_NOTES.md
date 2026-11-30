# FOTA implementation status

The original Step 1 smoke-test notes are superseded by `README_FOTA_IMPLEMENTATION.md`.

This project now contains the redirect-following HTTPS download path, streamed `+IPD` parsing, binary reception, CRC-32 gate, STM32F429 Sector 2 programming, Sector 3 backup, Sector 4 metadata, boot-time CRC validation, and WWDG trial rollback logic.

Before the first hardware update:

1. Set local Wi-Fi credentials in `Inc/fota_config.h`.
2. Build the application with `Application_Integration/STM32F429ZITX_APP.ld` and ensure its vector table is located at `0x08008000` (`VECT_TAB_OFFSET = 0x00008000U`).
3. Generate `firmware-update-app.manifest` from the exact application `.bin` using `tools/create_manifest.py`, and upload both assets to the GitHub Release. `FOTA_EXPECTED_CRC32` can optionally pin a release CRC.
4. Upload that exact `.bin` to the GitHub Release path configured in `FOTA_GITHUB_PATH`.
5. Read `README_FOTA_IMPLEMENTATION.md` and follow its staged hardware test sequence.

The source passed host-GCC syntax-only checks with the STM32F429 CMSIS headers. This is not a substitute for an ARM GCC/STM32CubeIDE build or on-board testing. No hardware update should be attempted until the target build succeeds and the application watchdog integration is in place.
