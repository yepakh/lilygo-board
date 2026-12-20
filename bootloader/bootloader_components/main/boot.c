// ESP-IDF bootloader override, targeting ESP32-S3 and ESP-IDF 4.4.7.
#include <stdint.h>
#include <sys/reent.h>
#include "bootloader_init.h"
#include "bootloader_utility.h"
#include "bootloader_common.h"
#include "bootloader_flash_priv.h"
#include "esp_flash_encrypt.h"
#include "esp_image_format.h"
#include "soc/rtc_cntl_reg.h"
#include "../../../libraries/LilyGoSetup/src/UpdaterBootPolicy.h"
#include "../../../libraries/LilyGoSetup/src/BaseFirmwarePolicy.h"

static int read_base_state(BaseState *state) {
    BaseState records[2];
    bool valid[2];
    for (int i = 0; i < 2; ++i) {
        // Raw reads bypass the bootloader's cached decrypt mapping after writes.
        if (bootloader_flash_read(BASE_STATE_OFFSET + i * BASE_STATE_SECTOR,
                                  &records[i], sizeof records[i], false) != ESP_OK) return -2;
        valid[i] = baseRecordValid(&records[i]);
    }
    int index = baseNewestRecord(records, valid);
    if (index < 0) { *state = baseInitialState(); return -1; }
    *state = records[index];
    return index;
}

static bool write_base_state(BaseState *state, int previous) {
    int next = previous == 0 ? 1 : 0;
    uint32_t offset = BASE_STATE_OFFSET + next * BASE_STATE_SECTOR;
    state->sequence++;
    baseSeal(state);
    bool encrypted = esp_flash_encryption_enabled();
    // The state record is word aligned. Encrypted flash is outside this layout's support.
    if (encrypted || bootloader_flash_erase_sector(offset / BASE_STATE_SECTOR) != ESP_OK ||
        bootloader_flash_write(offset, state, sizeof *state, false) != ESP_OK) return false;
    BaseState check;
    return bootloader_flash_read(offset, &check, sizeof check, false) == ESP_OK &&
           baseRecordValid(&check) && !memcmp(state, &check, sizeof check);
}

static int base_boot_partition(bootloader_state_t *partitions, BaseState *base, int record) {
    uint32_t phase = base->phase;
    int slot = baseBoot(base);
    if (phase != BASE_IDLE && !write_base_state(base, record))
        return base->confirmed_slot ? TEST_APP_INDEX : FACTORY_INDEX;
    // Check a trial before using the factory loader, which can fall back to app slots.
    if (phase == BASE_PENDING && base->phase == BASE_TRIAL) {
        esp_image_metadata_t image;
        const esp_partition_pos_t *part = slot ? &partitions->test : &partitions->factory;
        if (!part->size || bootloader_load_image(part, &image) != ESP_OK) {
            int current = read_base_state(base);
            if (current == -2) bootloader_reset();
            baseBoot(base);
            write_base_state(base, current);
            slot = (int)base->confirmed_slot;
        }
    }
    return slot ? TEST_APP_INDEX : FACTORY_INDEX;
}

void __attribute__((noreturn)) call_start_cpu0(void) {
    if (bootloader_init() != ESP_OK) bootloader_reset();
    bootloader_state_t state = {0};
    if (!bootloader_utility_load_partition_table(&state)) bootloader_reset();
    const int reason = bootloader_common_get_reset_reason(0);
    volatile uint32_t *const ticket = (volatile uint32_t *)(uintptr_t)LILYGO_BOOT_TICKET_ADDRESS;
    const bool softwareReset = reason == RTC_SW_SYS_RESET || reason == RTC_SW_CPU_RESET;
    const bool deepSleep = reason == DEEPSLEEP_RESET;
    const uint32_t value = softwareReset || deepSleep ? *ticket : 0;
    // Leave application RTC memory untouched on ordinary deep-sleep wake.
    if (!deepSleep || value == LILYGO_SETUP_SLEEP_MAGIC) *ticket = 0;
    BaseState base;
    int record = read_base_state(&base);
    if (record == -2) bootloader_reset();
    int index = FACTORY_INDEX;
    if (base.phase != BASE_TRIAL && lilygoBootInstalledApp(deepSleep, softwareReset, value)) {
        index = bootloader_utility_get_selected_boot_partition(&state);
        if (index == INVALID_INDEX) index = base_boot_partition(&state, &base, record);
    } else {
        index = base_boot_partition(&state, &base, record);
    }
    bootloader_utility_load_boot_image(&state, index);
}


struct _reent *__getreent(void) { return _GLOBAL_REENT; }


