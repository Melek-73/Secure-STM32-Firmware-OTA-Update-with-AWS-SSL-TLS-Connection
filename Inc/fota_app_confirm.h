#ifndef FOTA_APP_CONFIRM_H_
#define FOTA_APP_CONFIRM_H_
/* Call confirm only after application self-tests have passed.
 * During trial, refresh WWDG very early and periodically; fota_app_confirm() commits and system-resets on success. */
int fota_app_confirm(void);
void fota_app_watchdog_refresh(void);
#endif
