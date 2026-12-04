/* Host test for platform/esp_compat: the ESP-IDF calls the QoS apps use. */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

#include "esp_crc.h"
#include "esp_err.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"

static int g_failed = 0;
static int g_passed = 0;

#define CHECK(cond)                                              \
  do {                                                           \
    if (cond) {                                                  \
      ++g_passed;                                                \
    } else {                                                     \
      ++g_failed;                                                \
      std::printf("[FAIL] %s:%d %s\n", __FILE__, __LINE__, #cond); \
    }                                                            \
  } while (0)

static void test_crc32()
{
  /* Standard CRC-32 check value; ESP-IDF esp_crc32_le(0, ...) gives the same. */
  const char *text = "123456789";
  CHECK(esp_crc32_le(0, reinterpret_cast<const uint8_t *>(text), 9) ==
        0xCBF43926u);
  /* Chaining two calls equals one call over the whole buffer. */
  const uint32_t part = esp_crc32_le(0, reinterpret_cast<const uint8_t *>(text), 4);
  CHECK(esp_crc32_le(part, reinterpret_cast<const uint8_t *>(text + 4), 5) ==
        0xCBF43926u);
}

static void test_timer_monotonic()
{
  const int64_t first = esp_timer_get_time();
  usleep(2000);
  const int64_t second = esp_timer_get_time();
  CHECK(second - first >= 2000);
}

static void test_heap_budget()
{
  const uint32_t before = esp_get_free_heap_size();
  void *block = std::malloc(1 << 20);
  std::memset(block, 1, 1 << 20);
  const uint32_t during = esp_get_free_heap_size();
  CHECK(during < before);
  CHECK(esp_get_minimum_free_heap_size() <= during);
  std::free(block);
}

static void test_nvs_roundtrip()
{
  char dir[] = "/tmp/esp_compat_nvs_XXXXXX";
  CHECK(mkdtemp(dir) != nullptr);
  setenv("MROS2_POSIX_NVS_DIR", dir, 1);

  CHECK(nvs_flash_init() == ESP_OK);
  nvs_handle_t handle = 0;
  CHECK(nvs_open("bench", NVS_READWRITE, &handle) == ESP_OK);
  uint32_t value = 0;
  CHECK(nvs_get_u32(handle, "runs", &value) == ESP_ERR_NVS_NOT_FOUND);
  CHECK(nvs_set_u32(handle, "runs", 42) == ESP_OK);
  CHECK(nvs_commit(handle) == ESP_OK);
  CHECK(nvs_get_u32(handle, "runs", &value) == ESP_OK);
  CHECK(value == 42);
  nvs_close(handle);

  CHECK(nvs_flash_erase() == ESP_OK);
  CHECK(nvs_flash_init() == ESP_OK);
  CHECK(nvs_open("bench", NVS_READWRITE, &handle) == ESP_OK);
  CHECK(nvs_get_u32(handle, "runs", &value) == ESP_ERR_NVS_NOT_FOUND);
  nvs_close(handle);
  rmdir(dir);
}

int main()
{
  test_crc32();
  test_timer_monotonic();
  test_heap_budget();
  test_nvs_roundtrip();
  std::printf("esp_compat: %d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
