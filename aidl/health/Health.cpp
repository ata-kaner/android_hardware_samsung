/*
 * Copyright (C) 2021 The Android Open Source Project
 * Copyright (C) 2022 The LineageOS Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <unistd.h>

#include <android-base/logging.h>
#include <android/binder_interface_utils.h>
#include <health-impl/Health.h>
#include <health/utils.h>

#ifndef CHARGER_FORCE_NO_UI
#define CHARGER_FORCE_NO_UI 0
#endif

#if !CHARGER_FORCE_NO_UI
#include <health-impl/ChargerUtils.h>
#endif

#ifndef __ANDROID_RECOVERY__
#include <samsung-charger/SamsungCharger.h>
#include <samsung-health/BatteryData.h>
#include <samsung-health/ShortDetection.h>
#include <samsung-health/WirelessChargerAuth.h>
#endif

using aidl::android::hardware::health::BatteryChargingPolicy;
using aidl::android::hardware::health::BatteryHealthData;
using aidl::android::hardware::health::HalHealthLoop;
using aidl::android::hardware::health::Health;
using aidl::android::hardware::health::HealthInfo;

#ifndef __ANDROID_RECOVERY__
static hardware::samsung::health::BatteryData batteryData;
static hardware::samsung::health::ShortDetection shortDetection;
static hardware::samsung::health::WirelessChargerAuth wirelessChargerAuth;
#endif

#if !CHARGER_FORCE_NO_UI
using aidl::android::hardware::health::charger::ChargerCallback;
using aidl::android::hardware::health::charger::ChargerModeMain;
#endif

static constexpr const char* gInstanceName = "default";
static constexpr std::string_view gChargerArg{"--charger"};

#ifdef __ANDROID_RECOVERY__
void private_healthd_board_init() {}
int private_healthd_board_battery_update(HealthInfo*) {
    return 0;
}
#else   // !__ANDROID__RECOVERY__
void private_healthd_board_init() {
    batteryData.RestoreBattType();
    batteryData.RestoreRtcStatus();
    shortDetection.RestoreCisdData();
    batteryData.RestoreCapacityMax();
    batteryData.RestoreRepcap1st();
    batteryData.RestoreFullCapacity();
    batteryData.RestoreBatteryCycle();
    batteryData.RestoreAfterManufactured();
    batteryData.RestorePrevBattData();
    batteryData.RestoreErrWthm();
    batteryData.RestoreUsbHwParam();
    batteryData.InitCableCount();
}

int private_healthd_board_battery_update(HealthInfo* health_info) {
    batteryData.UpdateSecPowerSupply(health_info);
    batteryData.UpdateSecHealthStatus(health_info);
    batteryData.UpdateBatteryProtection(health_info);
    wirelessChargerAuth.Update(*health_info);
    shortDetection.UpdateCableCount(*health_info);
    shortDetection.UpdateCisdData();
    batteryData.UpdateCapacityMax();
    batteryData.UpdateRepcap1st();
    batteryData.UpdatePrevBattData();
    batteryData.UpdateAgingHistory(*health_info);
    batteryData.UpdateErrWthm();
    batteryData.UpdateUsbHwParam();
    return 0;
}

namespace aidl::android::hardware::health::implementation {

class SamsungHealth : public Health {
  public:
    SamsungHealth(std::string_view instance_name, std::unique_ptr<healthd_config>&& config,
                  ::hardware::samsung::health::BatteryData* battery_data)
        : Health(std::move(instance_name), std::move(config)), battery_data_(battery_data) {}

    void SetCharger(std::shared_ptr<::hardware::samsung::health::SamsungCharger> charger) {
        charger_ = std::move(charger);
    }

    void UpdateHealthInfo(HealthInfo* health_info) override {
        private_healthd_board_battery_update(health_info);
        if (charger_) {
            charger_->OnHealthInfoUpdate(*health_info);
        }
    }

    ndk::ScopedAStatus getChargingPolicy(BatteryChargingPolicy* out) override {
        if (!battery_data_) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        int val = battery_data_->GetChargingPolicy();
        *out = static_cast<BatteryChargingPolicy>(val);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingPolicy(BatteryChargingPolicy in_value) override {
        if (!battery_data_) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        int ret = battery_data_->SetChargingPolicy(static_cast<int>(in_value));
        if (ret == -ENOENT) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        if (ret != 0) {
            return ndk::ScopedAStatus::fromStatus(STATUS_BAD_VALUE);
        }
        return ndk::ScopedAStatus::ok();
    }

  private:
    ::hardware::samsung::health::BatteryData* battery_data_;
    std::shared_ptr<::hardware::samsung::health::SamsungCharger> charger_;
};

}  // namespace aidl::android::hardware::health::implementation
#endif  // __ANDROID_RECOVERY__

#if !CHARGER_FORCE_NO_UI
namespace aidl::android::hardware::health {
class ChargerCallbackImpl : public ChargerCallback {
  public:
#ifndef __ANDROID_RECOVERY__
    ChargerCallbackImpl(const std::shared_ptr<Health>& service,
                        std::shared_ptr<::hardware::samsung::health::SamsungCharger> charger)
        : ChargerCallback(service), charger_(std::move(charger)) {}
#else
    using ChargerCallback::ChargerCallback;
#endif
    bool ChargerEnableSuspend() override {
#ifndef __ANDROID_RECOVERY__
        if (charger_ && charger_->ShouldInhibitSuspend()) {
            return false;
        }
#endif
        return true;
    }
    std::optional<bool> ChargerShouldKeepScreenOn() override {
#ifndef __ANDROID_RECOVERY__
        if (charger_ && charger_->ShouldInhibitSuspend()) {
            return true;
        }
#endif
        return ChargerCallback::ChargerShouldKeepScreenOn();
    }

  private:
#ifndef __ANDROID_RECOVERY__
    std::shared_ptr<::hardware::samsung::health::SamsungCharger> charger_;
#endif
};
}  // namespace aidl::android::hardware::health
#endif

int main(int argc, char** argv) {
#ifdef __ANDROID_RECOVERY__
    android::base::InitLogging(argv, android::base::KernelLogger);
#endif

    // make a default health service
    auto config = std::make_unique<healthd_config>();
    ::android::hardware::health::InitHealthdConfig(config.get());
    if (access("/sys/class/power_supply/battery/time_to_full_now", R_OK) == 0) {
        config->batteryChargeTimeToFullNowPath = "/sys/class/power_supply/battery/time_to_full_now";
    }
    if (access("/sys/class/power_supply/battery/battery_cycle", R_OK) == 0) {
        config->batteryCycleCountPath = "/sys/class/power_supply/battery/battery_cycle";
    }
    if (access("/sys/class/power_supply/battery/batt_current_ua_avg", R_OK) == 0) {
        config->batteryCurrentAvgPath = "/sys/class/power_supply/battery/batt_current_ua_avg";
    }
#ifdef __ANDROID_RECOVERY__
    auto binder = ndk::SharedRefBase::make<Health>(gInstanceName, std::move(config));
#else
    auto binder = ndk::SharedRefBase::make<
            aidl::android::hardware::health::implementation::SamsungHealth>(
            gInstanceName, std::move(config), &batteryData);
#endif

    private_healthd_board_init();

    if (argc >= 2 && argv[1] == gChargerArg) {
#if !CHARGER_FORCE_NO_UI
#ifndef __ANDROID_RECOVERY__
        auto charger = std::make_shared<hardware::samsung::health::SamsungCharger>();
        charger->Init();
        binder->SetCharger(charger);
        return ChargerModeMain(
                binder, std::make_shared<aidl::android::hardware::health::ChargerCallbackImpl>(
                                binder, std::move(charger)));
#else
        return ChargerModeMain(
                binder,
                std::make_shared<aidl::android::hardware::health::ChargerCallbackImpl>(binder));
#endif
#endif

        LOG(INFO) << "Starting charger mode without UI.";
    } else {
        LOG(INFO) << "Starting health HAL.";
    }

    auto hal_health_loop = std::make_shared<HalHealthLoop>(binder, binder);
    return hal_health_loop->StartLoop();
}
