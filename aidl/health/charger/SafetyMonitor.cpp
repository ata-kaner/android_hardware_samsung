/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SamsungSafetyMonitor"

#include <sys/reboot.h>

#include <chrono>
#include <string>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>

#include "samsung-charger/SafetyMonitor.h"

using ::aidl::android::hardware::health::BatteryHealth;
using ::aidl::android::hardware::health::BatteryStatus;
using ::aidl::android::hardware::health::HealthInfo;
using ::android::base::ParseUint;
using ::android::base::ReadFileToString;
using ::android::base::Trim;

namespace hardware {
namespace samsung {
namespace health {

SafetyMonitor::SafetyMonitor() {}

SafetyMonitor::~SafetyMonitor() {
    CancelFaultShutdown();
    vibrator_.StopRepeating();
}

void SafetyMonitor::Init() {
    vibrator_.Init();
}

bool SafetyMonitor::ShouldInhibitSuspend() const {
    return water_active_.load() || overheat_limit_active_.load();
}

void SafetyMonitor::StartFaultShutdown(const char* reason) {
    std::lock_guard<std::mutex> lock(shutdown_mutex_);
    if (shutdown_pending_) {
        return;
    }
    if (shutdown_thread_.joinable()) {
        shutdown_thread_.join();
    }
    shutdown_pending_ = true;
    shutdown_cancel_ = false;
    LOG(WARNING) << "Scheduling power-off in 3s: " << reason;
    shutdown_thread_ = std::thread([this]() {
        std::unique_lock<std::mutex> lk(shutdown_mutex_);
        bool cancelled = shutdown_cv_.wait_for(lk, std::chrono::seconds(3),
                                               [this]() { return shutdown_cancel_; });
        shutdown_pending_ = false;
        if (!cancelled) {
            LOG(WARNING) << "Fault timeout expired, powering off";
            reboot(RB_POWER_OFF);
        }
    });
}

void SafetyMonitor::CancelFaultShutdown() {
    {
        std::lock_guard<std::mutex> lock(shutdown_mutex_);
        if (!shutdown_pending_) {
            return;
        }
        shutdown_cancel_ = true;
    }
    shutdown_cv_.notify_all();
    if (shutdown_thread_.joinable()) {
        shutdown_thread_.join();
    }
}

void SafetyMonitor::Update(const HealthInfo& health_info) {
    uint32_t misc_event = 0;
    std::string val;
    if (ReadFileToString(kMiscEventSysfs, &val)) {
        ParseUint(Trim(val), &misc_event);
    }

    if (misc_event & kMiscFactoryRebootBit) {
        LOG(INFO) << "Factory reboot requested via batt_misc_event";
        reboot(RB_AUTOBOOT);
        return;
    }

    std::string raw_health;
    if (ReadFileToString(kHealthSysfs, &val)) {
        raw_health = Trim(val);
    }

    bool temp_cutoff = health_info.batteryTemperatureTenthsCelsius >= 850;
    bool water = (misc_event & kMiscWaterBit) != 0 && !temp_cutoff;
    bool loose = (misc_event & kMiscLooseBit) != 0;
    bool overheat_limit =
            health_info.batteryStatus == BatteryStatus::NOT_CHARGING &&
            ((misc_event & kMiscOverheatLimitBit) != 0 || raw_health == "OverheatLimit");

    bool prev_repeating = ShouldInhibitSuspend();
    water_active_.store(water);
    overheat_limit_active_.store(overheat_limit);
    bool now_repeating = ShouldInhibitSuspend();

    if (now_repeating && !prev_repeating) {
        vibrator_.StartRepeating();
    } else if (!now_repeating && prev_repeating) {
        vibrator_.StopRepeating();
    }

    if (loose && !loose_active_) {
        vibrator_.Vibrate(1000);
    }
    loose_active_ = loose;

    bool interrupted = health_info.batteryStatus == BatteryStatus::NOT_CHARGING &&
                       (health_info.batteryHealth == BatteryHealth::OVERHEAT ||
                        health_info.batteryHealth == BatteryHealth::COLD ||
                        health_info.batteryHealth == BatteryHealth::UNSPECIFIED_FAILURE);
    if (interrupted && !interrupt_active_ && !now_repeating) {
        vibrator_.Vibrate(1000);
    }
    interrupt_active_ = interrupted;

    bool abnormal_voltage = health_info.batteryHealth == BatteryHealth::OVER_VOLTAGE ||
                            raw_health == "Under voltage";
    bool zero_drain = health_info.batteryHealth != BatteryHealth::GOOD &&
                      health_info.batteryCurrentAverageMicroamps < 0 &&
                      health_info.batteryLevel <= 0;

    if (abnormal_voltage) {
        StartFaultShutdown("abnormal voltage");
    } else if (zero_drain) {
        StartFaultShutdown("over-current drain at 0%");
    } else {
        CancelFaultShutdown();
    }
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
