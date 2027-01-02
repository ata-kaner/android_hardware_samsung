/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "BatteryData"

#include <aidl/android/hardware/thermal/IThermal.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/hardware/thermal/1.0/types.h>
#include <android/hardware/thermal/2.0/IThermal.h>
#include <vendor/samsung/hardware/thermal/1.0/ISehThermal.h>
#include <algorithm>
#include <cmath>

#include "samsung-health/BatteryData.h"
#include "samsung-health/Utils.h"

using ::aidl::android::hardware::health::BatteryHealth;
using ::aidl::android::hardware::health::BatteryStatus;
using ::aidl::android::hardware::health::HealthInfo;
using ::android::base::ParseInt;
using ::android::base::ReadFileToString;
using ::android::base::Split;
using ::android::base::Trim;
using ::android::base::WriteFully;
using ::android::base::WriteStringToFile;

namespace hardware {
namespace samsung {
namespace health {

int ChargingTempBucket(int temp) {
    if (temp >= 550) return 0;  // >= 55.0
    if (temp > 449) return 1;   // 45.0 .. 54.9
    if (temp >= 100) return 2;  // 10.0 .. 44.9
    if (temp >= -50) return 3;  // -5.0 .. 9.9
    return 4;                   // < -5.0
}

BatteryData::BatteryData() {}

void BatteryData::RestorePrevBattData() {
    if (access(kPrevBattEfs, F_OK) != 0) {
        WriteEfs(kPrevBattEfs, "0, 0, 0, 0\n");
    }
    if (access(kPrevBattSysfs, W_OK) != 0) {
        return;
    }
    std::string efs_data;
    if (!ReadFileToString(kPrevBattEfs, &efs_data)) {
        return;
    }
    std::string trimmed = Trim(efs_data);
    if (!trimmed.empty() && trimmed.size() < 1023) {
        WriteSysfs(kPrevBattSysfs, trimmed + "\n");
    }
}

void BatteryData::UpdatePrevBattData() {
    std::string sysfs_data;
    if (!ReadFileToString(kPrevBattSysfs, &sysfs_data)) {
        return;
    }
    std::string efs_data;
    ReadFileToString(kPrevBattEfs, &efs_data);

    std::string sysfs_trim = Trim(sysfs_data);
    if (sysfs_trim.empty() || sysfs_trim == Trim(efs_data)) {
        return;
    }
    LOG(INFO) << "update previous battery data " << sysfs_trim;
    WriteEfs(kPrevBattEfs, sysfs_trim + "\n");
}

void BatteryData::UpdateSecPowerSupply(HealthInfo* health_info) {
    std::string val;
    if (!health_info->chargerWirelessOnline && ReadFileToString(kWirelessOnlineSysfs, &val) &&
        Trim(val) != "0") {
        std::string sec_type;
        if (ReadFileToString(kWirelessSecTypeSysfs, &sec_type) && Trim(sec_type) == "Wireless") {
            health_info->chargerWirelessOnline = true;
        }
    }
    if (!health_info->chargerDockOnline && ReadFileToString(kPogoOnlineSysfs, &val) &&
        Trim(val) != "0") {
        std::string sec_type;
        if (ReadFileToString(kPogoSecTypeSysfs, &sec_type) && Trim(sec_type) == "POGO") {
            health_info->chargerDockOnline = true;
        }
    }
}

void BatteryData::UpdateSecHealthStatus(HealthInfo* health_info) {
    if (health_info->batteryHealth != BatteryHealth::UNKNOWN) {
        return;
    }
    std::string val;
    if (!ReadFileToString(kHealthSysfs, &val)) {
        return;
    }
    std::string health = Trim(val);
    if (health == "OverheatLimit") {
        health_info->batteryHealth = BatteryHealth::OVERHEAT;
    } else if (health == "Under voltage") {
        health_info->batteryHealth = BatteryHealth::UNSPECIFIED_FAILURE;
    }
}

void BatteryData::UpdateBatteryProtection(HealthInfo* health_info) {
    if (health_info->batteryLevel < 85) {
        return;
    }
    std::string val;
    int full_cap = 0;
    if (!ReadFileToString(kFullCapacitySysfs, &val) || !ParseInt(Trim(val), &full_cap) ||
        full_cap <= 0 || full_cap >= 100) {
        return;
    }
    uint32_t misc_event = 0;
    if (!ReadFileToString(kMiscEventSysfs, &val) || !android::base::ParseUint(Trim(val), &misc_event)) {
        return;
    }
    if (misc_event & (1u << 24)) {
        health_info->batteryStatus = BatteryStatus::FULL;
    }
}

void BatteryData::UpdateAgingHistory(const HealthInfo& health_info) {
    int64_t now = static_cast<int64_t>(time(nullptr));
    bool charging = isChargerOnline(health_info);
    bool consider_flush = true;

    if (ah_have_prev_) {
        int64_t elapsed = now - ah_last_time_;
        if (elapsed < 0 || elapsed > kAgingMaxElapsed) {
            LOG(WARNING) << "Invalid elapsed time " << elapsed;
            consider_flush = false;
        } else {
            int bucket = ChargingTempBucket(ah_prev_temp_);
            if (!ah_prev_charging_) {
                ah_time_[bucket] += elapsed;
            } else {
                int delta = health_info.batteryLevel - ah_prev_level_;
                if (delta > 0) {
                    ah_cap_[bucket] += delta;
                }
            }
            ah_ts_[bucket] = now;
            ah_accum_time_ += static_cast<int>(elapsed);
            if (charging != ah_prev_charging_) {
                ah_accum_time_ += kAgingChargeChangeBoost;
            }
        }
    }

    if (consider_flush && ah_accum_time_ >= kAgingFlushThreshold) {
        FlushAgingHistory(now);
        ah_accum_time_ = 0;
        for (int i = 0; i < kNumTempBuckets; i++) {
            ah_cap_[i] = 0;
            ah_time_[i] = 0;
        }
    }

    ah_last_time_ = now;
    ah_prev_temp_ = health_info.batteryTemperatureTenthsCelsius;
    ah_prev_level_ = health_info.batteryLevel;
    ah_prev_charging_ = charging;
    ah_have_prev_ = true;
}

void BatteryData::FlushAgingHistory(int64_t now) {
    uint64_t out_ts;
    int32_t out_cap[kNumTempBuckets];
    uint64_t out_time[kNumTempBuckets];
    uint64_t out_tsb[kNumTempBuckets];

    std::string content;
    if (ReadFileToString(kBattTempChargeEfs, &content) && !content.empty()) {
        std::vector<std::string> tok = Split(content, ",");
        auto field_ll = [&](size_t i) -> long long {
            return i < tok.size() ? strtoll(Trim(tok[i]).c_str(), nullptr, 10) : 0;
        };
        auto field_ull = [&](size_t i) -> uint64_t {
            return i < tok.size() ? strtoull(Trim(tok[i]).c_str(), nullptr, 10) : 0;
        };
        out_ts = field_ull(0);
        for (int i = 0; i < kNumTempBuckets; i++) {
            out_cap[i] = ah_cap_[i] + static_cast<int32_t>(field_ll(1 + i));
            out_time[i] = static_cast<uint64_t>(ah_time_[i]) + field_ull(6 + i);
            out_tsb[i] = ah_ts_[i] >= 1 ? static_cast<uint64_t>(ah_ts_[i]) : field_ull(11 + i);
        }
    } else {
        LOG(ERROR) << kBattTempChargeEfs << " does not exist";
        out_ts = static_cast<uint64_t>(now);
        for (int i = 0; i < kNumTempBuckets; i++) {
            out_cap[i] = ah_cap_[i];
            out_time[i] = static_cast<uint64_t>(ah_time_[i]);
            out_tsb[i] = static_cast<uint64_t>(ah_ts_[i]);
        }
    }

    std::string record = std::to_string(out_ts) + ",";
    for (int i = 0; i < kNumTempBuckets; i++) record += std::to_string(out_cap[i]) + ",";
    for (int i = 0; i < kNumTempBuckets; i++) record += std::to_string(out_time[i]) + ",";
    for (int i = 0; i < kNumTempBuckets; i++) record += std::to_string(out_tsb[i]) + ",";
    record += "\n";

    int fd = open(kBattTempChargeEfs, O_RDWR | O_CREAT | O_CLOEXEC, 0660);
    if (fd < 0) {
        PLOG(ERROR) << "failed to open " << kBattTempChargeEfs;
        return;
    }
    fchown(fd, 1000 /* AID_SYSTEM */, 1000);
    if (!WriteFully(fd, record.data(), record.size())) {
        PLOG(ERROR) << "failed to write history to " << kBattTempChargeEfs;
    }
    close(fd);
}

void BatteryData::RestoreRtcStatus() {
    // Locate the RTC status node.
    const char* rtc_path = nullptr;
    int index = -1;
    if (access(kRtcStatusSysfs0, F_OK) == 0) {
        rtc_path = kRtcStatusSysfs0;
        index = 0;
    } else if (access(kRtcStatusSysfs1, F_OK) == 0) {
        rtc_path = kRtcStatusSysfs1;
        index = 1;
    } else {
        LOG(ERROR) << "Could not access rtc_status node";
        return;
    }
    LOG(INFO) << "rtc_status: Found index: " << index;

    int rtc_value = 0;
    std::string tmp;
    if (ReadFileToString(rtc_path, &tmp)) ParseInt(Trim(tmp), &rtc_value);

    // Seed the /efs reset counter (rtcc) if it does not exist yet.
    if (access(kRtcStatusEfs, F_OK) != 0) {
        if (WriteEfs(kRtcStatusEfs, "0")) {
            LOG(INFO) << "initialized rtcc";
        } else {
            LOG(ERROR) << "Could not create " << kRtcStatusEfs;
        }
    }

    if (rtc_value == 0) {
        LOG(INFO) << "RTC was not reset";
        return;
    }

    std::string prev;
    if (!ReadFileToString(kPrevBattEfs, &prev)) {
        LOG(ERROR) << "Could not access " << kPrevBattEfs;
        return;
    }
    int volt = 0;
    int temp = 0;
    int jig = 0;
    int chg = 0;
    if (sscanf(prev.c_str(), "%d, %d, %d, %d", &volt, &temp, &jig, &chg) != 4) {
        LOG(ERROR) << "Broken " << kPrevBattEfs;
        return;
    }
    LOG(INFO) << "rtc_status (volt:" << volt << ", temp:" << temp << ", jig:" << jig
              << ", chg:" << chg << ")";

    if (volt < 3700 || temp < 200 || temp > 300 || jig != 0) {
        return;
    }

    int rtcc = 0;
    if (ReadFileToString(kRtcStatusEfs, &tmp)) ParseInt(Trim(tmp), &rtcc);
    LOG(INFO) << "Update rtcc(" << (rtcc + 1) << ")";
    WriteEfs(kRtcStatusEfs, std::to_string(rtcc + 1));
}

void BatteryData::RestoreBattType() {
    std::string batt_type_sysfs = kBattTypeSysfs;
    if (access(batt_type_sysfs.c_str(), R_OK) != 0) {
        return;
    }

    int presence = 0;
    int auth = 0;
    std::string tmp;
    if (ReadFileToString(kSecAuthPresence, &tmp)) ParseInt(Trim(tmp), &presence);
    if (ReadFileToString(kSecAuthBattAuth, &tmp)) ParseInt(Trim(tmp), &auth);

    // Fallback to EFS QR if sec_auth is not present
    const char* qr_source = (presence == 1 && auth == 1) ? kSecAuthQrCode : kHwParamBattQrEfs;
    std::string qr;
    if (!ReadFileToString(qr_source, &qr)) {
        return;
    }
    qr = Trim(qr);

    auto plus = qr.rfind('+');
    if (plus != std::string::npos && plus < 40) {
        qr = qr.substr(0, plus + 1) + "XXXXXXX";
    }
    LOG(INFO) << "initial batt_type: " << qr;

    WriteSysfs(batt_type_sysfs, qr);
}

void BatteryData::RestoreCapacityMax() {
    if (access(kCapacityMaxSysfs, W_OK) != 0) {
        return;
    }
    std::string content;
    int value = 0;
    if (ReadFileToString(kCapacityMaxEfs, &content) && ParseInt(Trim(content), &value) &&
        value > 0) {
        oldCapacityMax = value;
        WriteSysfs(kCapacityMaxSysfs, std::to_string(value) + "\n");
    } else {
        oldCapacityMax = 1000;
    }
}

void BatteryData::UpdateCapacityMax() {
    std::string content;
    if (oldCapacityMax < 0) {
        if (ReadFileToString(kCapacityMaxEfs, &content)) {
            ParseInt(Trim(content), &oldCapacityMax);
        }
    }

    if (!ReadFileToString(kCapacityMaxSysfs, &content)) {
        return;
    }
    int value = 0;
    if (!ParseInt(Trim(content), &value)) {
        return;
    }
    if (value == oldCapacityMax) {
        return;
    }
    LOG(INFO) << "" << kCapacityMaxEfs << " " << value << " (was " << oldCapacityMax << ")";
    if (WriteEfs(kCapacityMaxEfs, std::to_string(value) + "\n")) {
        oldCapacityMax = value;
    }
}

void BatteryData::RestoreRepcap1st() {
    if (access(kRepcap1stSysfs, W_OK) != 0) {
        return;
    }
    std::string content;
    int value = 0;
    if (ReadFileToString(kRepcap1stEfs, &content) && ParseInt(Trim(content), &value) && value > 0) {
        oldRepcap1st = value;
        WriteSysfs(kRepcap1stSysfs, std::to_string(value) + "\n");
    } else {
        oldRepcap1st = 0;
    }
}

void BatteryData::UpdateRepcap1st() {
    std::string content;
    if (oldRepcap1st < 0) {
        if (ReadFileToString(kRepcap1stEfs, &content)) {
            ParseInt(Trim(content), &oldRepcap1st);
        }
    }
    if (!ReadFileToString(kRepcap1stSysfs, &content)) {
        return;
    }
    int value = 0;
    if (!ParseInt(Trim(content), &value) || value == oldRepcap1st) {
        return;
    }
    if (WriteEfs(kRepcap1stEfs, std::to_string(value) + "\n")) {
        oldRepcap1st = value;
    }
}

void BatteryData::RestoreFullCapacity() {
    if (access(kFullCapacitySysfs, W_OK) != 0) {
        return;
    }
    std::string content;
    int value = 0;
    if (ReadFileToString(kFullCapacityEfs, &content) && ParseInt(Trim(content), &value) &&
        value >= 0) {
        WriteSysfs(kFullCapacitySysfs, std::to_string(value) + "\n");
    }
}

void BatteryData::RestoreBatteryCycle() {
    if (access(kBatteryCycleSysfs, W_OK) != 0) {
        return;
    }
    std::string content;
    int value = 0;
    if (ReadFileToString(kDischargeLevelEfs, &content) && ParseInt(Trim(content), &value) &&
        value > 0) {
        WriteSysfs(kBatteryCycleSysfs, std::to_string(value / 100) + "\n");
    }
}

void BatteryData::RestoreAfterManufactured() {
    if (access(kAfterManufacturedSysfs, W_OK) != 0) {
        return;
    }
    std::string content;
    int value = 0;
    if (ReadFileToString(kAfterManufacturedEfs, &content) && ParseInt(Trim(content), &value) &&
        value > 0) {
        WriteSysfs(kAfterManufacturedSysfs, std::to_string(value) + "\n");
    }
}

void BatteryData::RestoreErrWthm() {
    if (access(kErrWthmSysfs, F_OK) != 0) {
        return;
    }
    std::string val_str;
    int err_wthm = 0;
    if (ReadFileToString(kErrWthmEfs, &val_str)) {
        ParseInt(Trim(val_str), &err_wthm);
    }
    LOG(INFO) << "initial err_wthm: '" << err_wthm << "'";
    oldErrWthm = err_wthm;
    if (err_wthm > 0) {
        WriteStringToFile(std::to_string(err_wthm) + "\n", kErrWthmSysfs);
    }
}

void BatteryData::UpdateErrWthm() {
    std::string val_str;
    if (!ReadFileToString(kErrWthmSysfs, &val_str)) {
        return;
    }
    int err_wthm = 0;
    if (!ParseInt(Trim(val_str), &err_wthm)) {
        return;
    }
    if (err_wthm != oldErrWthm) {
        LOG(INFO) << "errWthm " << err_wthm << ", mOldErrWthm " << oldErrWthm;
        if (WriteEfs(kErrWthmEfs, std::to_string(err_wthm) + "\n")) {
            oldErrWthm = err_wthm;
        }
    }
}

namespace {

bool TryReadAidlSkinTemp(float* out_max_temp) {
    ndk::SpAIBinder thermalBinder(
            AServiceManager_checkService("android.hardware.thermal.IThermal/default"));
    if (thermalBinder.get() == nullptr) {
        return false;
    }

    auto thermalSvc = ::aidl::android::hardware::thermal::IThermal::fromBinder(thermalBinder);
    if (thermalSvc == nullptr) {
        return false;
    }

    std::vector<::aidl::android::hardware::thermal::Temperature> temps;
    auto status = thermalSvc->getTemperaturesWithType(
            ::aidl::android::hardware::thermal::TemperatureType::SKIN, &temps);
    if (!status.isOk() || temps.empty()) {
        return false;
    }

    bool found = false;
    float max_temp = 0.0f;
    for (const auto& t : temps) {
        if (!std::isfinite(t.value)) {
            continue;
        }
        max_temp = found ? std::max(max_temp, t.value) : t.value;
        found = true;
    }
    if (!found) {
        return false;
    }
    *out_max_temp = max_temp;
    return true;
}

bool TryReadHidlSkinTemp(float* out_max_temp) {
    using ::android::hardware::hidl_vec;
    using ::android::hardware::thermal::V1_0::ThermalStatus;
    using ::android::hardware::thermal::V1_0::ThermalStatusCode;
    using ::vendor::samsung::hardware::thermal::V1_0::ISehThermal;
    using ::vendor::samsung::hardware::thermal::V1_0::SehTemperature;
    using ::vendor::samsung::hardware::thermal::V1_0::SehTemperatureType;
    using ::vendor::samsung::hardware::thermal::V1_0::SehTempScope;

    constexpr float kMinTemp = static_cast<float>(SehTempScope::VALID_MIN) / 10.0f;
    constexpr float kMaxTemp = static_cast<float>(SehTempScope::VALID_MAX) / 10.0f;

    auto sehThermal = ISehThermal::tryGetService();
    if (sehThermal != nullptr) {
        bool found = false;
        float max_temp = 0.0f;
        auto ret = sehThermal->sehGetTypeTemperatures(
                SehTemperatureType::SKIN,
                [&](const ThermalStatus& status, const hidl_vec<SehTemperature>& temps) {
                    if (status.code != ThermalStatusCode::SUCCESS) {
                        return;
                    }
                    for (const auto& t : temps) {
                        if (!std::isfinite(t.value) || t.value < kMinTemp || t.value > kMaxTemp) {
                            continue;
                        }
                        max_temp = found ? std::max(max_temp, t.value) : t.value;
                        found = true;
                    }
                });
        if (ret.isOk() && found) {
            *out_max_temp = max_temp;
            return true;
        }
    }

    auto hidlThermal = ::android::hardware::thermal::V2_0::IThermal::tryGetService();
    if (hidlThermal != nullptr) {
        bool found = false;
        float max_temp = 0.0f;
        auto ret = hidlThermal->getCurrentTemperatures(
                true, ::android::hardware::thermal::V2_0::TemperatureType::SKIN,
                [&](const ThermalStatus& status,
                    const hidl_vec<::android::hardware::thermal::V2_0::Temperature>& temps) {
                    if (status.code != ThermalStatusCode::SUCCESS) {
                        return;
                    }
                    for (const auto& t : temps) {
                        if (!std::isfinite(t.value)) {
                            continue;
                        }
                        max_temp = found ? std::max(max_temp, t.value) : t.value;
                        found = true;
                    }
                });
        if (ret.isOk() && found) {
            *out_max_temp = max_temp;
            return true;
        }
    }

    return false;
}

}  // namespace

void BatteryData::UpdateLrpSysfs() {
    if (access(kLrpSysfs, W_OK) != 0) {
        return;
    }

    float max_temp = 0.0f;
    if (!TryReadAidlSkinTemp(&max_temp) && !TryReadHidlSkinTemp(&max_temp)) {
        return;
    }

    WriteSysfs(kLrpSysfs, std::to_string(static_cast<int>(max_temp * 10.0f)));
}

void BatteryData::InitCableCount() {
    int fd = open(kCableCountEfs, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0) {
        fchown(fd, 1000 /* AID_SYSTEM */, 1000);
        fchmod(fd, 0600);
        close(fd);
    }
}

int BatteryData::GetBsoh() {
    std::string val;
    if (access(kSbpFgSoeSysfs, R_OK) == 0 && access(kSbpFg2SoeSysfs, R_OK) == 0) {
        int fg1 = 0;
        int fg2 = 0;
        if (ReadFileToString(kSbpFgSoeSysfs, &val)) ParseInt(Trim(val), &fg1);
        if (ReadFileToString(kSbpFg2SoeSysfs, &val)) ParseInt(Trim(val), &fg2);
        return (fg1 + fg2) / 2;
    }
    if (access(kStateOfHealthSysfs, R_OK) == 0) {
        int soh = 0;
        if (ReadFileToString(kStateOfHealthSysfs, &val)) ParseInt(Trim(val), &soh);
        return soh;
    }
    if (access(kBsohEfs, R_OK) == 0) {
        if (!ReadFileToString(kBsohEfs, &val)) {
            return -1;
        }
        std::string trimmed = Trim(val);
        char* end = nullptr;
        errno = 0;
        float f = std::strtof(trimmed.c_str(), &end);
        if (errno != 0 || end == trimmed.c_str() || *end != '\0' || !std::isfinite(f)) {
            return -1;
        }
        return static_cast<int>(f);
    }
    if (access(kAsocEfs, R_OK) == 0) {
        int asoc = 0;
        if (ReadFileToString(kAsocEfs, &val)) ParseInt(Trim(val), &asoc);
        return asoc;
    }
    return 0;
}

int BatteryData::GetChargingPolicy() {
    std::string s;
    if (!ReadFileToString(kChargingPolicySysfs, &s)) {
        return 1;
    }
    int val = 1;
    ParseInt(Trim(s), &val);
    return val;
}

int BatteryData::SetChargingPolicy(int policy) {
    if (access(kChargingPolicySysfs, W_OK) != 0) {
        return -ENOENT;
    }
    if (!WriteStringToFile(std::to_string(policy) + "\n", kChargingPolicySysfs)) {
        LOG(ERROR) << "setChargingPolicy fail";
        return -EINVAL;
    }
    return 0;
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
