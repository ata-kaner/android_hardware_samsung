/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/health/HealthInfo.h>

#include "samsung-charger/ChargerLights.h"
#include "samsung-charger/SafetyMonitor.h"
#include "samsung-charger/SelfDischarge.h"

namespace hardware {
namespace samsung {
namespace health {

class SamsungCharger {
  public:
    SamsungCharger();

    void Init();
    void OnHealthInfoUpdate(const ::aidl::android::hardware::health::HealthInfo& health_info);
    bool ShouldInhibitSuspend() const;

  private:
    ChargerLights lights_;
    SafetyMonitor safety_monitor_;
    SelfDischarge self_discharge_;
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
