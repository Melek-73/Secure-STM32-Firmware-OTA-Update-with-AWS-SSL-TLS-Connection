#ifndef FOTA_CONFIG_H_
#define FOTA_CONFIG_H_

/* Keep credentials local. Never commit real Wi-Fi credentials. */
#define FOTA_WIFI_SSID             "xxxx"
#define FOTA_WIFI_PASSWORD         "xxxx"

#define FOTA_GITHUB_HOST           "github.com"
#define FOTA_GITHUB_PORT           443U
#define FOTA_GITHUB_PATH           "/Melek-73/Secure-STM32-Firmware-OTA-Update-with-AWS-SSL-TLS-Connection/releases/download/v1.0/firmware-update-app.bin"
#define FOTA_MANIFEST_PATH         "/Melek-73/Secure-STM32-Firmware-OTA-Update-with-AWS-SSL-TLS-Connection/releases/download/v1.0/firmware-update-app.manifest"
#define FOTA_RELEASE_HOST           "release-assets.githubusercontent.com"

/* STM32F429ZITx: keep the application in Sector 2 (16 KiB). */
#define FOTA_APP_START             0x08008000U //New application location
#define FOTA_APP_MAX_SIZE          0x00004000U
#define FOTA_BACKUP_START          0x0800C000U /* Sector 3, 16 KiB */
#define FOTA_META_START            0x08010000U /* Sector 4, 64 KiB */
#define FOTA_FLASH_SECTOR_SIZE     0x00004000U //Sector size used for backup
#define FOTA_META_MAGIC            0x464F5441U /*Identifies valid FOTA metadata (FOTA)*/
#define FOTA_META_FORMAT           0x00000001U /*Metadata format version*/

/* Optional pinned CRC. Zero uses the CRC in the HTTPS-downloaded manifest.
 * A non-zero value additionally pins the accepted release image to this CRC.
 */
#define FOTA_EXPECTED_CRC32        0x00000000U

/* Download once when metadata is blank. Confirmed/rolled-back states skip it. */
#define FOTA_AUTO_UPDATE_ON_BOOT   1U		/*Enables automatic update at boot*/

#define FOTA_HTTP_HEADER_MAX       8192U
#define FOTA_URL_MAX               4096U
#define FOTA_HTTP_REQUEST_MAX      4608U
#define FOTA_AT_TIMEOUT_MS         5000U
#define FOTA_WIFI_TIMEOUT_MS       30000U
#define FOTA_TLS_TIMEOUT_MS        20000U
#define FOTA_HTTP_TIMEOUT_MS       30000U
#define FOTA_SEND_TIMEOUT_MS       10000U

#endif /* FOTA_CONFIG_H_ */
