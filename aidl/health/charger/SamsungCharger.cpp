/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "samsung-charger/SamsungCharger.h"

using ::aidl::android::hardware::health::HealthInfo;

namespace hardware {
namespace samsung {
namespace health {

SamsungCharger::SamsungCharger() {}

void SamsungCharger::Init() {
    safety_monitor_.Init();
    lights_.Init();
    lights_.SetBacklight(255);
}

void SamsungCharger::OnHealthInfoUpdate(const HealthInfo& health_info) {
    self_discharge_.Update();
    safety_monitor_.Update(health_info);
    lights_.UpdateLed(health_info, false);
}

bool SamsungCharger::ShouldInhibitSuspend() const {
    return safety_monitor_.ShouldInhibitSuspend();
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
