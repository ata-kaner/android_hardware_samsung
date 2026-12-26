/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/health/HealthInfo.h>
#include <string>

namespace hardware {
namespace samsung {
namespace health {

class ChargerLights {
  public:
    ChargerLights();
    void Init();
    void SetBacklight(int brightness);
    void UpdateLed(const ::aidl::android::hardware::health::HealthInfo& health_info,
                   bool suspended);

  private:
    void UpdateLcdState(bool on);

    static constexpr const char* kLcdPaths[] = {
            "/sys/class/leds/lcd-backlight/brightness",
            "/sys/class/backlight/panel0-backlight/brightness",
            "/sys/class/backlight/panel/brightness",
            "/sys/class/backlight/sprd_backlight/brightness",
    };
    static constexpr const char* kBatteryLcdSysfs = "/sys/class/power_supply/battery/lcd";
    static constexpr const char* kLedPatternSysfs = "/sys/class/sec/led/led_pattern";

    std::string lcd_path_;
    bool led_supported_ = false;
    int last_lcd_state_ = -1;
    int last_led_pattern_ = -1;
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
