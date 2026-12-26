/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/health/HealthInfo.h>

namespace hardware {
namespace samsung {
namespace health {

class BatteryData {
  public:
    BatteryData();
    void RestorePrevBattData();
    void UpdatePrevBattData();
    void UpdateSecPowerSupply(::aidl::android::hardware::health::HealthInfo* health_info);
    void UpdateSecHealthStatus(::aidl::android::hardware::health::HealthInfo* health_info);
    void UpdateBatteryProtection(::aidl::android::hardware::health::HealthInfo* health_info);
    void UpdateAgingHistory(const ::aidl::android::hardware::health::HealthInfo& health_info);
    void FlushAgingHistory(int64_t now);
    void RestoreRtcStatus();
    void RestoreCapacityMax();
    void UpdateCapacityMax();
    void RestoreRepcap1st();
    void UpdateRepcap1st();
    void RestoreFullCapacity();
    void RestoreBatteryCycle();
    void RestoreAfterManufactured();
    void RestoreBattType();

    void RestoreErrWthm();
    void UpdateErrWthm();
    void RestoreUsbHwParam();
    void UpdateUsbHwParam();
    void InitCableCount();

    int GetBsoh();
    int GetChargingPolicy();
    int SetChargingPolicy(int policy);

  private:
    const char* kCapacityMaxSysfs = "/sys/class/power_supply/battery/batt_capacity_max";
    const char* kCapacityMaxEfs = "/efs/Battery/batt_capacity_max";
    const char* kRepcap1stSysfs = "/sys/class/power_supply/battery/batt_repcap_1st";
    const char* kRepcap1stEfs = "/efs/Battery/batt_repcap_1st";
    const char* kFullCapacitySysfs = "/sys/class/power_supply/battery/batt_full_capacity";
    const char* kFullCapacityEfs = "/efs/Battery/batt_full_capacity";
    const char* kWirelessOnlineSysfs = "/sys/class/power_supply/wireless/online";
    const char* kWirelessSecTypeSysfs = "/sys/class/power_supply/wireless/sec_type";
    const char* kPogoOnlineSysfs = "/sys/class/power_supply/pogo/online";
    const char* kPogoSecTypeSysfs = "/sys/class/power_supply/pogo/sec_type";
    const char* kHealthSysfs = "/sys/class/power_supply/battery/health";
    const char* kMiscEventSysfs = "/sys/class/power_supply/battery/batt_misc_event";
    const char* kBatteryCycleSysfs = "/sys/class/power_supply/battery/battery_cycle";
    const char* kDischargeLevelEfs = "/efs/FactoryApp/batt_discharge_level";
    const char* kAfterManufacturedSysfs = "/sys/class/power_supply/battery/batt_after_manufactured";
    const char* kAfterManufacturedEfs = "/efs/FactoryApp/batt_after_manufactured";

    const char* kPrevBattSysfs = "/sys/class/power_supply/battery/prev_battery_data";
    const char* kPrevBattEfs = "/efs/FactoryApp/prev_batt_data";
    const char* kRtcStatusSysfs0 = "/sys/power/rtc_status";
    const char* kRtcStatusSysfs1 = "/sys/class/sec/rtc/rtc_status";
    const char* kRtcStatusEfs = "/efs/FactoryApp/rtc_status";
    const char* kBattTempChargeEfs = "/efs/FactoryApp/batt_temp_charge";

    const char* kErrWthmSysfs = "/sys/class/power_supply/battery/err_wthm";
    const char* kErrWthmEfs = "/efs/Battery/err_wthm";
    const char* kUsbHwParamSysfs = "/sys/class/usb_notify/usb_control/usb_hw_param";
    const char* kUsbHwParamEfs = "/efs/usb_hw_param/usb_hw_param.log";
    const char* kCableCountEfs = "/efs/FactoryApp/batt_cable_count";

    const char* kStateOfHealthSysfs = "/sys/class/power_supply/battery/state_of_health";
    const char* kSbpFgSoeSysfs = "/sys/class/power_supply/sbp-fg/battery_state_of_health";
    const char* kSbpFg2SoeSysfs = "/sys/class/power_supply/sbp-fg-2/battery_state_of_health";
    const char* kBsohEfs = "/efs/FactoryApp/bsoh";
    const char* kAsocEfs = "/efs/FactoryApp/asoc";

    const char* kManufacturingDateSysfs = "/sys/class/power_supply/battery/manufacturing_date";
    const char* kFirstUsageDateSysfs = "/sys/class/power_supply/battery/first_usage_date";
    const char* kChargingPolicySysfs = "/sys/class/power_supply/battery/charging_policy";

    const char* kBattTypeSysfs = "/sys/class/power_supply/battery/batt_type";
    const char* kSecAuthPresence = "/sys/class/power_supply/sec_auth/presence";
    const char* kSecAuthBattAuth = "/sys/class/power_supply/sec_auth/batt_auth";
    const char* kSecAuthQrCode = "/sys/class/power_supply/sec_auth/qr_code";
    const char* kHwParamBattQrEfs = "/efs/FactoryApp/HwParamBattQR";

    int oldCapacityMax = -1;
    int oldRepcap1st = -1;
    int oldErrWthm = -1;

    int64_t kAgingMaxElapsed = 7200;     // (2h): longer gaps (suspend) are discarded
    int kAgingFlushThreshold = 1800;     // 30min of accumulated time triggers a flush
    int kAgingChargeChangeBoost = 1800;  // a charge-state change forces the next flush

    static constexpr int kNumTempBuckets = 5;
    bool ah_have_prev_ = false;              // false until the first sample is recorded
    int64_t ah_last_time_ = 0;               // wall-clock seconds of the previous poll
    int ah_prev_temp_ = 0;                   // previous battery temperature (tenths degC)
    int ah_prev_level_ = 0;                  // previous battery level (%)
    bool ah_prev_charging_ = false;          // whether a charger was online at the previous poll
    int ah_accum_time_ = 0;                  // seconds accumulated since the last flush
    int32_t ah_cap_[kNumTempBuckets] = {};   // capacity (%) charged while in each temp bucket
    int64_t ah_time_[kNumTempBuckets] = {};  // seconds discharging in each temp bucket
    int64_t ah_ts_[kNumTempBuckets] = {};    // last time (s) each temp bucket was touched
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
