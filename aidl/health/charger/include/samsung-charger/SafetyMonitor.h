/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/health/HealthInfo.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "samsung-charger/Vibrator.h"

namespace hardware {
namespace samsung {
namespace health {

class SafetyMonitor {
  public:
    SafetyMonitor();
    ~SafetyMonitor();

    void Init();
    void Update(const ::aidl::android::hardware::health::HealthInfo& health_info);
    bool ShouldInhibitSuspend() const;

  private:
    void StartFaultShutdown(const char* reason);
    void CancelFaultShutdown();

    static constexpr const char* kMiscEventSysfs = "/sys/class/power_supply/battery/batt_misc_event";
    static constexpr const char* kHealthSysfs = "/sys/class/power_supply/battery/health";

    static constexpr uint32_t kMiscWaterBit = 1u << 0;
    static constexpr uint32_t kMiscLooseBit = 1u << 2;
    static constexpr uint32_t kMiscOverheatLimitBit = 1u << 20;
    static constexpr uint32_t kMiscFactoryRebootBit = 1u << 29;

    Vibrator vibrator_;

    std::atomic<bool> water_active_{false};
    std::atomic<bool> overheat_limit_active_{false};
    bool loose_active_ = false;
    bool interrupt_active_ = false;

    std::mutex shutdown_mutex_;
    std::condition_variable shutdown_cv_;
    bool shutdown_pending_ = false;
    bool shutdown_cancel_ = false;
    std::thread shutdown_thread_;
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
