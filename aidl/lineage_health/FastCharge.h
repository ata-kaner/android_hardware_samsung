/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/vendor/lineage/health/BnFastCharge.h>

#include <string>

namespace aidl {
namespace vendor {
namespace lineage {
namespace health {

class FastCharge : public BnFastCharge {
  public:
    FastCharge();

    ndk::ScopedAStatus getSupportedFastChargeModes(int64_t* _aidl_return) override;
    ndk::ScopedAStatus getFastChargeMode(FastChargeMode* _aidl_return) override;
    ndk::ScopedAStatus setFastChargeMode(FastChargeMode in_mode,
                                         FastChargeMode* _aidl_return) override;

    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    static bool waitForAccess(const char* path, int mode);
    static bool probePdDisable();
    static bool readDisableNode(const std::string& path, bool* disabled,
                                ndk::ScopedAStatus* errorStatus);

    int64_t mSupportedModes = 0;
    std::string mAfcDisableNode;
    bool mSupportsPdDisable = false;
    bool mSupportsWirelessFastCharge = false;
    bool mWirelessFastChargeEnabled = true;
};

}  // namespace health
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
