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

#if !CHARGER_FORCE_NO_UI
using aidl::android::hardware::health::charger::ChargerCallback;
using aidl::android::hardware::health::charger::ChargerModeMain;
#endif

static constexpr const char* gInstanceName = "default";
static constexpr std::string_view gChargerArg{"--charger"};

#ifndef __ANDROID_RECOVERY__
namespace aidl::android::hardware::health::implementation {

class SamsungHealth : public Health {
  public:
    SamsungHealth(std::string_view instance_name, std::unique_ptr<healthd_config>&& config)
        : Health(std::move(instance_name), std::move(config)) {}

    void Init() {
        battery_data_.RestoreBattType();
        battery_data_.RestorePrevBattData();
        battery_data_.RestoreRtcStatus();
        short_detection_.RestoreCisdData();
        battery_data_.RestoreCapacityMax();
        battery_data_.RestoreRepcap1st();
        battery_data_.RestoreFullCapacity();
        battery_data_.RestoreBatteryCycle();
        battery_data_.RestoreAfterManufactured();
        battery_data_.RestoreErrWthm();
        battery_data_.RestoreUsbHwParam();
        battery_data_.InitCableCount();
    }

    void SetCharger(std::shared_ptr<::hardware::samsung::health::SamsungCharger> charger) {
        charger_ = std::move(charger);
    }

    void UpdateHealthInfo(HealthInfo* health_info) override {
        battery_data_.UpdateSecPowerSupply(health_info);
        battery_data_.UpdateSecHealthStatus(health_info);
        battery_data_.UpdateBatteryProtection(health_info);
        wireless_auth_.Update(*health_info);
        short_detection_.UpdateCableCount(*health_info);
        short_detection_.UpdateCisdData();
        battery_data_.UpdateCapacityMax();
        battery_data_.UpdateRepcap1st();
        battery_data_.UpdatePrevBattData();
        battery_data_.UpdateAgingHistory(*health_info);
        battery_data_.UpdateErrWthm();
        battery_data_.UpdateUsbHwParam();
        if (charger_) {
            charger_->OnHealthInfoUpdate(*health_info);
        }
    }

    ndk::ScopedAStatus getBatteryHealthData(BatteryHealthData* out) override {
        auto status = Health::getBatteryHealthData(out);
        if (out->batteryStateOfHealth <= 0) {
            int bsoh = battery_data_.GetBsoh();
            if (bsoh > 0) {
                out->batteryStateOfHealth = bsoh;
            }
        }
        return status;
    }

    ndk::ScopedAStatus getChargingPolicy(BatteryChargingPolicy* out) override {
        *out = static_cast<BatteryChargingPolicy>(battery_data_.GetChargingPolicy());
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus setChargingPolicy(BatteryChargingPolicy in_value) override {
        int ret = battery_data_.SetChargingPolicy(static_cast<int>(in_value));
        if (ret == -ENOENT) {
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
        if (ret != 0) {
            return ndk::ScopedAStatus::fromStatus(STATUS_BAD_VALUE);
        }
        return ndk::ScopedAStatus::ok();
    }

  private:
    ::hardware::samsung::health::BatteryData battery_data_;
    ::hardware::samsung::health::ShortDetection short_detection_;
    ::hardware::samsung::health::WirelessChargerAuth wireless_auth_;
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
            gInstanceName, std::move(config));
    binder->Init();
#endif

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
