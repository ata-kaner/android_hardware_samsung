/*
 * SPDX-FileCopyrightText: 2022-2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ChargingControl.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

#define LOG_TAG "vendor.lineage.health-service.samsung"

namespace aidl {
namespace vendor {
namespace lineage {
namespace health {

ndk::ScopedAStatus ChargingControl::getChargingEnabled(bool* _aidl_return) {
    std::string content;
    if (!android::base::ReadFileToString(CHARGING_ENABLED_NODE, &content, true)) {
        LOG(ERROR) << "Failed to read current charging enabled value: " << strerror(errno);
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    content = android::base::Trim(content);

    if (content == "1") {
        *_aidl_return = true;
    } else if (content == "0") {
        *_aidl_return = false;
    } else {
        LOG(ERROR) << "Unknown charging_enabled value: " << content;
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ChargingControl::setChargingEnabled(bool enabled) {
    if (!android::base::WriteStringToFile(enabled ? "1" : "0", CHARGING_ENABLED_NODE, true)) {
        LOG(ERROR) << "Failed to write to charging enable node: " << strerror(errno);
        return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
    }

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus ChargingControl::getChargingDeadline(int64_t* /* deadline */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::setChargingDeadline(int64_t /* deadline */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::getChargingLimit(ChargingLimitInfo* /* _aidl_return */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::setChargingLimit(const ChargingLimitInfo& /* limit */) {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

ndk::ScopedAStatus ChargingControl::getSupportedMode(int* _aidl_return) {
    *_aidl_return = 0;

    if (access(CHARGING_ENABLED_NODE, R_OK | W_OK) != 0) {
        LOG(ERROR) << "Can't access " << CHARGING_ENABLED_NODE << ": " << strerror(errno);
    } else {
        *_aidl_return = static_cast<int>(ChargingControlSupportedMode::TOGGLE) |
                        static_cast<int>(ChargingControlSupportedMode::BYPASS);
    }
    return ndk::ScopedAStatus::ok();
}

binder_status_t ChargingControl::dump(int fd, const char** /*args*/, uint32_t /*numArgs*/) {
    int supportedMode = 0;
    getSupportedMode(&supportedMode);

    bool isChargingEnabled = false;
    ndk::ScopedAStatus status = getChargingEnabled(&isChargingEnabled);

    dprintf(fd, "Charging control node: %s\n", CHARGING_ENABLED_NODE);
    dprintf(fd, "Charging control supported mode: %d\n", supportedMode);
    if (status.isOk()) {
        dprintf(fd, "Charging enabled: %s\n", isChargingEnabled ? "true" : "false");
    } else {
        dprintf(fd, "Charging enabled: unknown\n");
    }

    return STATUS_OK;
}

}  // namespace health
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
