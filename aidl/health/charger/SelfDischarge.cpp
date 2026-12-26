/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SamsungSelfDischarge"

#include <fstream>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>

#include "samsung-charger/SelfDischarge.h"
#include "samsung-health/Utils.h"

using ::android::base::ParseInt;
using ::android::base::ReadFileToString;
using ::android::base::Trim;

namespace hardware {
namespace samsung {
namespace health {

SelfDischarge::SelfDischarge() {}

void SelfDischarge::LoadCommands() {
    loaded_ = true;
    std::ifstream file(kSelfDischgUsageSysfs);
    if (!file.is_open()) {
        return;
    }

    bool in_stop = false;
    std::string line;
    while (std::getline(file, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty()) {
            continue;
        }
        if (trimmed == "[START]") {
            in_stop = false;
            continue;
        }
        if (trimmed == "[STOP]") {
            in_stop = true;
            continue;
        }
        if (trimmed == "[END]") {
            if (in_stop) break;
            continue;
        }
        if (trimmed[0] == '[') {
            continue;
        }

        size_t sep = trimmed.find_first_of(" \t");
        if (sep == std::string::npos) {
            continue;
        }
        std::string path = trimmed.substr(0, sep);
        std::string value = Trim(trimmed.substr(sep + 1));
        if (path.empty() || value.empty()) {
            continue;
        }

        if (in_stop) {
            disable_cmds_.emplace_back(std::move(path), std::move(value));
        } else {
            enable_cmds_.emplace_back(std::move(path), std::move(value));
        }
    }

    supported_ = !enable_cmds_.empty() && !disable_cmds_.empty();
    LOG(INFO) << "Loaded self-discharge commands: enable=" << enable_cmds_.size()
              << " disable=" << disable_cmds_.size();
}

void SelfDischarge::Apply(bool enable) {
    if (!loaded_) {
        LoadCommands();
    }
    if (!supported_) {
        return;
    }

    const auto& cmds = enable ? enable_cmds_ : disable_cmds_;
    for (const auto& [path, value] : cmds) {
        WriteSysfs(path, value);
    }
}

void SelfDischarge::Update() {
    std::string val;
    int enabled = 0;
    if (!ReadFileToString(kSwSelfDischargingSysfs, &val) || !ParseInt(Trim(val), &enabled)) {
        return;
    }

    bool want = (enabled == 1);
    if (want != active_) {
        active_ = want;
        Apply(want);
    }
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
