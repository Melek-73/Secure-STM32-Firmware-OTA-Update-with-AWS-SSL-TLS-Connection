#include "stm32f4xx.h"
#include "fpu.h"
#include "uart.h"
#include "timebase.h"
#include "circular_buffer.h"
#include "fota_processor.h"
#include "fota_storage.h"

int main(void)
{
    fpu_enable();
    timebase_init();
    debug_uart_init();
    circular_buffer_init();
    fota_storage_refresh_watchdog();
    delay(1000U); /* Allow the ESP-AT module and PC bridge to become ready. */

    /* A reset during READY/TRIAL means the candidate was not confirmed: restore backup. */
    if (fota_storage_recover_if_needed() != 0) {
        while (1) { __WFI(); }
    }

    /* Confirmed and rolled-back images are not downloaded repeatedly. */
    if (fota_storage_application_confirmed() || fota_storage_was_rolled_back()) {
        if (fota_storage_application_valid()) jump_to_app(FOTA_APP_START, 0);
    }

#if FOTA_AUTO_UPDATE_ON_BOOT
    firmware_update();
    if (g_fota_status == 0) {
        /* WWDG resets an unconfirmed trial app; next boot restores Sector 3. */
        jump_to_app(FOTA_APP_START, 1);
    }
    /* If installation reached READY but failed later, restore before considering a jump. */
    if (fota_storage_recover_if_needed() != 0) {
        while (1) { __WFI(); }
    }
#endif

    /* Network/CRC failure leaves the previous application untouched. */
    if (fota_storage_application_valid()) jump_to_app(FOTA_APP_START, 0);
    while (1) { __WFI(); }
}
