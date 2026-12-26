/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

namespace hardware {
namespace samsung {
namespace health {

class SelfDischarge {
  public:
    SelfDischarge();
    void Update();

  private:
    void LoadCommands();
    void Apply(bool enable);

    static constexpr const char* kSwSelfDischargingSysfs =
            "/sys/class/power_supply/battery/batt_sw_self_discharging";
    static constexpr const char* kSelfDischgUsageSysfs = "/sys/power/selfdischg_usage";

    bool loaded_ = false;
    bool supported_ = false;
    bool active_ = false;
    std::vector<std::pair<std::string, std::string>> enable_cmds_;
    std::vector<std::pair<std::string, std::string>> disable_cmds_;
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
