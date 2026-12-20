#include "boot_test_platform.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "../bootloader_components/main/boot.c"

struct _reent test_reent;
static uint8_t flash[2 * BASE_STATE_SECTOR], cached[sizeof flash];
static int failure, cache_reads;
static bool written, bad_image;
enum { FAIL_NONE, FAIL_ERASE, FAIL_WRITE, FAIL_READBACK, FAIL_READ };

esp_err_t bootloader_init(void) { return ESP_OK; }
void bootloader_reset(void) { abort(); }
bool bootloader_utility_load_partition_table(bootloader_state_t* state) { (void)state; return true; }
int bootloader_common_get_reset_reason(int cpu) { (void)cpu; return 0; }
int bootloader_utility_get_selected_boot_partition(const bootloader_state_t* state) { (void)state; return 0; }
void bootloader_utility_load_boot_image(const bootloader_state_t* state, int index) {
  (void)state; (void)index; abort();
}
esp_err_t bootloader_flash_read(size_t offset, void* dest, size_t size, bool decrypt) {
  assert(offset >= BASE_STATE_OFFSET && offset + size <= BASE_STATE_OFFSET + sizeof flash);
  if (decrypt) { ++cache_reads; memcpy(dest, cached + offset - BASE_STATE_OFFSET, size); return ESP_OK; }
  if (failure == FAIL_READ || (failure == FAIL_READBACK && written)) return ESP_FAIL;
  memcpy(dest, flash + offset - BASE_STATE_OFFSET, size);
  return ESP_OK;
}
esp_err_t bootloader_flash_erase_sector(size_t sector) {
  if (failure == FAIL_ERASE) return ESP_FAIL;
  size_t offset = sector * BASE_STATE_SECTOR - BASE_STATE_OFFSET;
  assert(offset + BASE_STATE_SECTOR <= sizeof flash);
  memset(flash + offset, 0xff, BASE_STATE_SECTOR);
  return ESP_OK;
}
esp_err_t bootloader_flash_write(size_t address, void* src, size_t size, bool encrypted) {
  assert(!encrypted);
  size_t offset = address - BASE_STATE_OFFSET;
  assert(offset + size <= sizeof flash);
  memcpy(flash + offset, src, failure == FAIL_WRITE ? size / 2 : size);
  written = true;
  return failure == FAIL_WRITE ? ESP_FAIL : ESP_OK;
}
bool esp_flash_encryption_enabled(void) { return false; }
esp_err_t bootloader_load_image(const esp_partition_pos_t* part, esp_image_metadata_t* image) {
  (void)part; (void)image; return bad_image ? ESP_FAIL : ESP_OK;
}

static void seed_pending(void) {
  BaseState state = baseInitialState();
  uint8_t hash[32] = {1};
  assert(baseStage(&state, 42, "2.0", hash));
  state.sequence = 10;
  baseSeal(&state);
  memset(flash, 0xff, sizeof flash);
  memcpy(flash, &state, sizeof state);
  memcpy(cached, flash, sizeof flash);  // Decrypted MMU reads stay stale after writes.
  failure = FAIL_NONE; written = false; bad_image = false; cache_reads = 0;
}

int main(void) {
  bootloader_state_t partitions = {{0x610000, 0x300000}, {0x910000, 0x300000}};
  BaseState state;
  seed_pending();
  int record = read_base_state(&state);
  assert(record == 0 && base_boot_partition(&partitions, &state, record) == TEST_APP_INDEX);
  assert(read_base_state(&state) == 1 && state.phase == BASE_TRIAL && cache_reads == 0);
  record = read_base_state(&state);
  assert(base_boot_partition(&partitions, &state, record) == FACTORY_INDEX);
  assert(read_base_state(&state) == 0 && state.phase == BASE_IDLE && state.notice == BASE_ROLLBACK);
  uint8_t hash[32] = {1};
  assert(!baseMayInstall(&state, 42, "2.0", hash));
  assert(baseMayInstall(&state, 43, "2.0", hash));

  for (int fault = FAIL_ERASE; fault <= FAIL_READBACK; ++fault) {
    seed_pending();
    record = read_base_state(&state);
    failure = fault;
    assert(base_boot_partition(&partitions, &state, record) == FACTORY_INDEX);
    failure = FAIL_NONE;
    record = read_base_state(&state);
    assert(record >= 0 && state.confirmed_slot == 0);
    if (fault == FAIL_READBACK) {
      assert(state.phase == BASE_TRIAL);
      assert(base_boot_partition(&partitions, &state, record) == FACTORY_INDEX);
    } else {
      assert(state.phase == BASE_PENDING);
    }
  }
  seed_pending();
  record = read_base_state(&state);
  bad_image = true;
  assert(base_boot_partition(&partitions, &state, record) == FACTORY_INDEX);
  assert(read_base_state(&state) >= 0 && state.phase == BASE_IDLE && state.notice == BASE_ROLLBACK);
  assert(cache_reads == 0);
  failure = FAIL_READ;
  assert(read_base_state(&state) == -2);
  return 0;
}
