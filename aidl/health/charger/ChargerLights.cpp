/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "ChargerLights"

#include <unistd.h>

#include <android-base/logging.h>

#include "samsung-charger/ChargerLights.h"
#include "samsung-health/Utils.h"

using ::aidl::android::hardware::health::BatteryHealth;
using ::aidl::android::hardware::health::BatteryStatus;
using ::aidl::android::hardware::health::HealthInfo;

namespace hardware {
namespace samsung {
namespace health {

ChargerLights::ChargerLights() {}

void ChargerLights::Init() {
    for (const char* path : kLcdPaths) {
        if (access(path, W_OK) == 0) {
            lcd_path_ = path;
            LOG(INFO) << "Found backlight path: " << lcd_path_;
            break;
        }
    }
    led_supported_ = (access(kLedPatternSysfs, W_OK) == 0);
}

void ChargerLights::SetBacklight(int brightness) {
    if (!lcd_path_.empty()) {
        WriteSysfs(lcd_path_, std::to_string(brightness & 0xff));
    }
    UpdateLcdState(brightness > 0);
}

void ChargerLights::UpdateLcdState(bool on) {
    int state = on ? 1 : 0;
    if (state == last_lcd_state_) {
        return;
    }
    if (WriteSysfs(kBatteryLcdSysfs, std::to_string(state))) {
        last_lcd_state_ = state;
    }
}

void ChargerLights::UpdateLed(const HealthInfo& health_info, bool suspended) {
    if (!led_supported_) {
        return;
    }

    int pattern = 0;
    if (health_info.batteryStatus == BatteryStatus::CHARGING && suspended) {
        pattern = 1;
    } else if (health_info.batteryStatus == BatteryStatus::FULL && suspended) {
        pattern = 5;
    } else if (health_info.batteryStatus == BatteryStatus::NOT_CHARGING &&
               (health_info.batteryHealth == BatteryHealth::OVERHEAT ||
                health_info.batteryHealth == BatteryHealth::COLD ||
                health_info.batteryHealth == BatteryHealth::UNSPECIFIED_FAILURE)) {
        pattern = 2;
    }

    if (pattern != last_led_pattern_) {
        if (WriteSysfs(kLedPatternSysfs, std::to_string(pattern))) {
            last_led_pattern_ = pattern;
        }
    }
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
