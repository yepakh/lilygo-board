// ESP-IDF bootloader override, targeting ESP32-S3 and ESP-IDF 4.4.7.
#include <stdint.h>
#include <sys/reent.h>
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"
#include "soc/rtc_cntl_reg.h"
#include "../../../libraries/LilyGoSetup/src/UpdaterBootPolicy.h"

void __attribute__((noreturn)) call_start_cpu0(void) {
    if (bootloader_init() != ESP_OK) bootloader_reset();
    bootloader_state_t state = {0};
    if (!bootloader_utility_load_partition_table(&state)) bootloader_reset();
    const int reason = bootloader_common_get_reset_reason(0);
    volatile uint32_t *const ticket = (volatile uint32_t *)LILYGO_BOOT_TICKET_ADDRESS;
    const bool softwareReset = reason == RTC_SW_SYS_RESET || reason == RTC_SW_CPU_RESET;
    const bool deepSleep = reason == DEEPSLEEP_RESET;
    const uint32_t value = softwareReset || deepSleep ? *ticket : 0;
    // Leave application RTC memory untouched on ordinary deep-sleep wake.
    if (!deepSleep || value == LILYGO_SETUP_SLEEP_MAGIC) *ticket = 0;
    int index = FACTORY_INDEX;
    if (lilygoBootInstalledApp(deepSleep, softwareReset, value)) {
        index = bootloader_utility_get_selected_boot_partition(&state);
        if (index == INVALID_INDEX) index = FACTORY_INDEX;
    }
    bootloader_utility_load_boot_image(&state, index);
}


struct _reent *__getreent(void) { return _GLOBAL_REENT; }


