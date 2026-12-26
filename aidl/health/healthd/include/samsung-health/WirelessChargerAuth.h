/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/health/HealthInfo.h>

#include <cstdint>
#include <vector>

namespace hardware {
namespace samsung {
namespace health {

class WirelessChargerAuth {
  public:
    WirelessChargerAuth();
    ~WirelessChargerAuth();

    void Update(const ::aidl::android::hardware::health::HealthInfo& health_info);

  private:
    bool OpenDevice();
    void CloseDevice();
    int IoctlWrite(const uint8_t* data, size_t len);
    bool IoctlRead(std::vector<uint8_t>* out, bool* sw_ok);

    void RequestPubKey();
    void HandleCertResponse();
    void HandleChallengeResponse();

    bool VerifyCertificate(const uint8_t pubkey[40], const uint8_t sig_r[21],
                           const uint8_t sig_s[21]);
    bool VerifyRandSignature(const uint8_t pubkey[40], const uint8_t challenge[16],
                             const uint8_t sig_r[21], const uint8_t sig_s[21]);

    static constexpr const char* kBattMiscDev = "/dev/batt_misc";
    static constexpr const char* kMiscEventSysfs = "/sys/class/power_supply/battery/batt_misc_event";

    int fd_ = -1;
    int stage_ = 0;
    bool prev_wireless_ = false;
    uint32_t prev_misc_event_ = 0;
    uint8_t charger_pubkey_[40] = {};
    uint8_t challenge_[16] = {};
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
