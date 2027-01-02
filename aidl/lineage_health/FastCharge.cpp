/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "FastCharge.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#define LOG_TAG "vendor.lineage.health-service.samsung"

namespace aidl {
namespace vendor {
namespace lineage {
namespace health {

namespace {

constexpr const char* kAfcDisableNodes[] = {
        "/sys/class/sec/switch/afc_disable",
        "/sys/class/sec/afc/afc_disable",
};
constexpr const char* kPdDisableNode = "/sys/class/power_supply/battery/pd_disable";
constexpr const char* kWirelessPadCtrlNode =
        "/sys/class/power_supply/battery/batt_hv_wireless_pad_ctrl";
constexpr const char* kWirelessFastChargeDisable = "1";
constexpr const char* kWirelessFastChargeEnable = "2";
constexpr int kOpenRetryCount = 10;
constexpr useconds_t kOpenRetryDelayUs = 10000;

}  // namespace

bool FastCharge::waitForAccess(const char* path, int mode) {
    if (access(path, F_OK) != 0) {
        return false;
    }

    for (int retries = 0; retries < kOpenRetryCount; retries++) {
        if (access(path, mode) == 0) {
            return true;
        }
        usleep(kOpenRetryDelayUs);
    }

    LOG(WARNING) << "Cannot access " << path << " with mode " << mode << ": " << strerror(errno);
    return false;
}

bool FastCharge::probePdDisable() {
    if (!waitForAccess(kPdDisableNode, R_OK | W_OK)) {
        return false;
    }

    std::string content;
    if (!android::base::ReadFileToString(kPdDisableNode, &content, true)) {
        LOG(WARNING) << "Failed to read " << kPdDisableNode << ": " << strerror(errno);
        return false;
    }
    content = android::base::Trim(content);
    if (content != "0" && content != "1") {
        LOG(WARNING) << "Unexpected " << kPdDisableNode << " value: " << content;
        return false;
    }

    // Samsung kernels expose SEC_BATTERY_ATTR(pd_disable) unconditionally, even
    // when CONFIG_PD_CHARGER_HV_DISABLE is unset; on those kernels every write
    // returns -EINVAL. Write back the current 1-byte value (without newline,
    // because sec_bat_store_attrs returns sec_set_param()'s bool = 1 rather
    // than count) to verify real kernel support.
    android::base::unique_fd fd(open(kPdDisableNode, O_WRONLY | O_CLOEXEC));
    if (fd < 0) {
        LOG(WARNING) << "Failed to open " << kPdDisableNode << " for write: " << strerror(errno);
        return false;
    }

    ssize_t written = TEMP_FAILURE_RETRY(write(fd.get(), content.data(), content.size()));
    if (written < 0) {
        if (errno == EINVAL) {
            LOG(INFO) << kPdDisableNode
                      << " returned EINVAL on probe (CONFIG_PD_CHARGER_HV_DISABLE unset); "
                         "SUPER_FAST_CHARGE disabled";
        } else {
            LOG(WARNING) << "Probe write to " << kPdDisableNode << " failed: " << strerror(errno);
        }
        return false;
    }
    if (static_cast<size_t>(written) != content.size()) {
        LOG(WARNING) << "Short probe write to " << kPdDisableNode << " (wrote " << written
                     << " of " << content.size() << " bytes)";
        return false;
    }

    return true;
}

bool FastCharge::readDisableNode(const std::string& path, bool* disabled,
                                 ndk::ScopedAStatus* errorStatus) {
    std::string content;
    if (!android::base::ReadFileToString(path, &content, true)) {
        LOG(ERROR) << "Failed to read " << path << ": " << strerror(errno);
        *errorStatus = ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        return false;
    }
    content = android::base::Trim(content);

    if (content == "1") {
        *disabled = true;
        return true;
    }
    if (content == "0") {
        *disabled = false;
        return true;
    }

    LOG(ERROR) << "Invalid value read from " << path << ": " << content;
    *errorStatus = ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    return false;
}

FastCharge::FastCharge() {
    for (const char* path : kAfcDisableNodes) {
        if (waitForAccess(path, R_OK | W_OK)) {
            mAfcDisableNode = path;
            break;
        }
    }

    mSupportsPdDisable = probePdDisable();

    // batt_hv_wireless_pad_ctrl is write-only in sec_battery_sysfs.c.
    mSupportsWirelessFastCharge = waitForAccess(kWirelessPadCtrlNode, W_OK);

    if (!mAfcDisableNode.empty()) {
        mSupportedModes |= static_cast<int64_t>(FastChargeMode::FAST_CHARGE);
    }
    if (mSupportsPdDisable) {
        mSupportedModes |= static_cast<int64_t>(FastChargeMode::SUPER_FAST_CHARGE);
    }
    if (mSupportedModes == 0 && mSupportsWirelessFastCharge) {
        mSupportedModes |= static_cast<int64_t>(FastChargeMode::FAST_CHARGE);
    }
    if (mSupportedModes != 0) {
        mSupportedModes |= static_cast<int64_t>(FastChargeMode::NONE);
    }

    LOG(INFO) << "Initialized FastCharge: afcNode="
              << (mAfcDisableNode.empty() ? "none" : mAfcDisableNode)
              << ", pdDisable=" << mSupportsPdDisable
              << ", wirelessFastCharge=" << mSupportsWirelessFastCharge
              << ", supportedModes=" << mSupportedModes;
}

ndk::ScopedAStatus FastCharge::getSupportedFastChargeModes(int64_t* _aidl_return) {
    *_aidl_return = mSupportedModes;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus FastCharge::getFastChargeMode(FastChargeMode* _aidl_return) {
    if (mSupportedModes == 0) {
        LOG(ERROR) << "Fast charge not supported";
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    const bool hasAfc = !mAfcDisableNode.empty();
    bool afcDisabled = true;
    bool pdDisabled = true;
    ndk::ScopedAStatus errorStatus;

    if (hasAfc && !readDisableNode(mAfcDisableNode, &afcDisabled, &errorStatus)) {
        return errorStatus;
    }

    if (mSupportsPdDisable && !readDisableNode(kPdDisableNode, &pdDisabled, &errorStatus)) {
        return errorStatus;
    }

    if (hasAfc && mSupportsPdDisable) {
        if (!pdDisabled) {
            *_aidl_return = FastChargeMode::SUPER_FAST_CHARGE;
        } else if (!afcDisabled) {
            *_aidl_return = FastChargeMode::FAST_CHARGE;
        } else {
            *_aidl_return = FastChargeMode::NONE;
        }
    } else if (hasAfc) {
        *_aidl_return = afcDisabled ? FastChargeMode::NONE : FastChargeMode::FAST_CHARGE;
    } else if (mSupportsPdDisable) {
        *_aidl_return = pdDisabled ? FastChargeMode::NONE : FastChargeMode::SUPER_FAST_CHARGE;
    } else {
        *_aidl_return =
                mWirelessFastChargeEnabled ? FastChargeMode::FAST_CHARGE : FastChargeMode::NONE;
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus FastCharge::setFastChargeMode(FastChargeMode in_mode,
                                                 FastChargeMode* _aidl_return) {
    if (mSupportedModes == 0 || (static_cast<int64_t>(in_mode) & mSupportedModes) == 0) {
        LOG(ERROR) << "Mode " << toString(in_mode) << " not supported!";
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    const bool enableAfc = (in_mode != FastChargeMode::NONE);
    const bool enablePd = (in_mode == FastChargeMode::SUPER_FAST_CHARGE);
    const bool enableWireless = (in_mode != FastChargeMode::NONE);
    const bool hasWired = !mAfcDisableNode.empty() || mSupportsPdDisable;

    if (!mAfcDisableNode.empty()) {
        const char* value = enableAfc ? "0" : "1";
        if (!android::base::WriteStringToFile(value, mAfcDisableNode, true)) {
            LOG(ERROR) << "Failed to write " << value << " to " << mAfcDisableNode << ": "
                       << strerror(errno);
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
    }

    if (mSupportsPdDisable) {
        // Must be a 1-byte write (no newline); see probePdDisable().
        const char* value = enablePd ? "0" : "1";
        if (!android::base::WriteStringToFile(value, kPdDisableNode, true)) {
            LOG(ERROR) << "Failed to write " << value << " to " << kPdDisableNode << ": "
                       << strerror(errno);
            return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        }
    }

    if (mSupportsWirelessFastCharge) {
        const char* value = enableWireless ? kWirelessFastChargeEnable : kWirelessFastChargeDisable;
        if (!android::base::WriteStringToFile(value, kWirelessPadCtrlNode, true)) {
            LOG(hasWired ? WARNING : ERROR)
                    << "Failed to write " << value << " to " << kWirelessPadCtrlNode << ": "
                    << strerror(errno);
            if (!hasWired) {
                return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
            }
        } else {
            mWirelessFastChargeEnabled = enableWireless;
        }
    }

    return getFastChargeMode(_aidl_return);
}

binder_status_t FastCharge::dump(int fd, const char** /*args*/, uint32_t /*numArgs*/) {
    int64_t supportedFastChargeModes = 0;
    getSupportedFastChargeModes(&supportedFastChargeModes);

    FastChargeMode fastChargeMode = FastChargeMode::NONE;
    ndk::ScopedAStatus status = getFastChargeMode(&fastChargeMode);

    dprintf(fd, "Fast charge supported modes: %ld\n", static_cast<long>(supportedFastChargeModes));
    if (status.isOk()) {
        dprintf(fd, "Fast charge mode: %s (%d)\n", toString(fastChargeMode).c_str(),
                static_cast<int>(fastChargeMode));
    } else {
        dprintf(fd, "Fast charge mode: unknown\n");
    }
    dprintf(fd, "AFC disable node: %s\n",
            mAfcDisableNode.empty() ? "none" : mAfcDisableNode.c_str());
    dprintf(fd, "PD disable supported: %s\n", mSupportsPdDisable ? "true" : "false");
    dprintf(fd, "Wireless fast charge supported: %s\n",
            mSupportsWirelessFastCharge ? "true" : "false");
    if (mSupportsWirelessFastCharge) {
        dprintf(fd, "Wireless fast charge enabled: %s\n",
                mWirelessFastChargeEnabled ? "true" : "false");
    }

    return STATUS_OK;
}

}  // namespace health
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
