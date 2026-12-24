// SPDX-FileCopyrightText: 2026 Stuart Parmenter
// SPDX-License-Identifier: MIT

// @file main.cpp
// @brief The grey levels a configuration really gives: measured, then shown
//
// This example demonstrates:
// - The refresh rate, the lit time of each bit plane and the grey levels left, at several brightnesses, read back
//   on the OE pin itself (ESP32-S3) and printed on the serial port
// - What missing levels look like, on ramps and slow dark scenes
//
// Build it with and without CONFIG_HUB75_LSB_OE_WEIGHTING, and compare.

#include "hub75.h"
#include "board_config.h"
#include "panels/scan_patterns.h"
#include "pictures.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>  // NOLINT(misc-header-include-cycle)
#include <freertos/task.h>

#include <cstdio>
#include <vector>

#if CONFIG_IDF_TARGET_ESP32S3
#include "oe_probe.h"
#endif

static const char *const TAG = "color_depth";

static constexpr int64_t PICTURE_US = 10 * 1000 * 1000;

#if CONFIG_IDF_TARGET_ESP32S3
// A table for a person, then a line to parse
static void print_result(int brightness, const OeProbe::Result &result) {
  printf("brightness %d: time each bit is lit in a refresh, share of the top bit (and the share it should have)\n",
         brightness);
  const float top = result.light_ns[HUB75_BIT_DEPTH - 1];
  for (int bit = 0; bit < HUB75_BIT_DEPTH; bit++) {
    printf("  bit %2d: %8.2f us  %.5f (%.5f)%s\n", bit, result.light_ns[bit] / 1000, result.light_ns[bit] / top,
           1.0f / (1 << (HUB75_BIT_DEPTH - 1 - bit)), bit <= result.transition ? "  sent once" : "");
  }
  printf("RESULT depth=%d weighting=%d brightness=%d transition=%d refresh_hz=%.2f levels=%d darker=%d\n",
         HUB75_BIT_DEPTH, HUB75_LSB_OE_WEIGHTING, brightness, result.transition, result.refresh_hz, result.levels,
         result.darker);
}

static void measure(Hub75Driver &driver, const Hub75Config &config) {
  static OeProbe probe;
  if (!probe.begin(config.pins.oe, hub75::get_effective_num_rows(config), config.min_refresh_rate)) {
    ESP_LOGE(TAG, "No RMT receiver for the OE pin");
    return;
  }
  for (const int brightness : {16, 32, 64, 128, 255}) {
    driver.set_brightness(brightness);
    vTaskDelay(pdMS_TO_TICKS(100));
    OeProbe::Result result;
    if (probe.measure(result)) {
      print_result(brightness, result);
    } else {
      ESP_LOGW(TAG, "Brightness %d: nothing measured", brightness);
    }
  }
  driver.set_brightness(config.brightness);
}
#endif

extern "C" void app_main() {
  const Hub75Config config = getMenuConfigSettings();
  Hub75Driver driver(config);
  if (!driver.begin()) {
    ESP_LOGE(TAG, "Failed to initialize HUB75 driver!");
    return;
  }
  const int width = driver.get_width(), height = driver.get_height();
  ESP_LOGI(TAG, "%dx%d, %d bits, HUB75_LSB_OE_WEIGHTING=%d", width, height, HUB75_BIT_DEPTH, HUB75_LSB_OE_WEIGHTING);

#if CONFIG_IDF_TARGET_ESP32S3
  measure(driver, config);
#else
  ESP_LOGI(TAG, "OE is only measured on the ESP32-S3: pictures only");
#endif

  std::vector<uint8_t> frame(static_cast<size_t>(width) * height * 3);
  for (int picture = 0;; picture = (picture + 1) % PICTURE_COUNT) {
    const int64_t start = esp_timer_get_time();
    int64_t draw_us = 0;
    int frames = 0;
    while (esp_timer_get_time() - start < PICTURE_US) {
      draw_picture(picture, esp_timer_get_time() / 1e6f, width, height, frame.data());
      const int64_t before = esp_timer_get_time();
      driver.draw_pixels(0, 0, width, height, frame.data(), Hub75PixelFormat::RGB888);
      draw_us += esp_timer_get_time() - before;
      frames++;
      if (config.double_buffer)
        driver.flip_buffer();
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_LOGI(TAG, "%s: draw_pixels %.2f ms", PICTURES[picture], draw_us / 1000.0f / frames);
  }
}
