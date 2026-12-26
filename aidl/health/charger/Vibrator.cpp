/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SamsungHealthVibrator"

#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <fstream>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/strings.h>

#include "samsung-charger/Vibrator.h"
#include "samsung-health/Utils.h"

using ::android::base::ReadFileToString;
using ::android::base::Trim;

namespace hardware {
namespace samsung {
namespace health {

namespace {
constexpr const char* kProcInputDevices = "/proc/bus/input/devices";
constexpr const char* kVibFunctionsSysfs = "/sys/class/vib_info_class/vib_support_info/functions";
constexpr const char* kVibFwLoadSysfs = "/sys/class/sec_vib_inputff/control/firmware_load";
constexpr const char* kTimedMultiFreqSysfs = "/sys/class/timed_output/vibrator/multi_freq";
constexpr const char* kTimedIntensitySysfs = "/sys/class/timed_output/vibrator/intensity";
constexpr const char* kTimedEnableSysfs = "/sys/class/timed_output/vibrator/enable";
constexpr const char* kLedStateSysfs = "/sys/class/leds/vibrator/state";
constexpr const char* kLedDurationSysfs = "/sys/class/leds/vibrator/duration";
constexpr const char* kLedActivateSysfs = "/sys/class/leds/vibrator/activate";
}  // namespace

Vibrator::Vibrator() {}

Vibrator::~Vibrator() {
    StopRepeating();
    if (input_fd_ >= 0) {
        close(input_fd_);
    }
}

void Vibrator::Init() {
    if (!DetectInputFf()) {
        return;
    }

    std::string funcs;
    if (ReadFileToString(kVibFunctionsSysfs, &funcs) &&
        funcs.find("COMMON_INPUTFF_INTERFACE") != std::string::npos) {
        common_inputff_ = true;
    }

    effect_ = {};
    effect_.id = -1;
    if (common_inputff_) {
        effect_.type = FF_CONSTANT;
        effect_.replay.length = 0;
        effect_.u.constant.level = 0x5d;
    } else {
        effect_.type = FF_PERIODIC;
        effect_.replay.length = 1000;
        effect_.u.periodic.waveform = FF_CUSTOM;
        effect_.u.periodic.custom_len = 2;
        effect_.u.periodic.custom_data = custom_data_;
    }

    WaitFirmwareLoad();
    use_inputff_ = true;
    LOG(INFO) << "Initialized inputff vibrator: " << input_path_;
}

bool Vibrator::DetectInputFf() {
    std::ifstream file(kProcInputDevices);
    if (!file.is_open()) {
        return false;
    }

    std::string line;
    bool matched = false;
    while (std::getline(file, line)) {
        if (line.empty()) {
            matched = false;
            continue;
        }
        if (line.find("N: Name=\"sec_vibrator_inputff\"") != std::string::npos) {
            matched = true;
            continue;
        }
        if (matched && line.rfind("H: Handlers=", 0) == 0) {
            std::string handler = Trim(line.substr(12));
            size_t space = handler.find(' ');
            if (space != std::string::npos) {
                handler = handler.substr(0, space);
            }
            if (!handler.empty()) {
                input_path_ = "/dev/input/" + handler;
                return true;
            }
        }
    }
    return false;
}

void Vibrator::WaitFirmwareLoad() {
    std::string val;
    for (int i = 0; i < 20; i++) {
        if (!ReadFileToString(kVibFwLoadSysfs, &val) || val.empty() || val[0] == '1') {
            return;
        }
        usleep(500000);
    }
}

void Vibrator::VibrateInputFf(int duration_ms) {
    if (input_fd_ < 0) {
        input_fd_ = TEMP_FAILURE_RETRY(open(input_path_.c_str(), O_RDWR | O_CLOEXEC));
        if (input_fd_ < 0) {
            PLOG(ERROR) << "Failed to open " << input_path_;
            return;
        }
    }

    if (effect_.id != -1) {
        TEMP_FAILURE_RETRY(ioctl(input_fd_, EVIOCRMFF, effect_.id));
        effect_.id = -1;
    }

    effect_.replay.length = static_cast<uint16_t>(duration_ms);
    if (TEMP_FAILURE_RETRY(ioctl(input_fd_, EVIOCSFF, &effect_)) < 0) {
        PLOG(ERROR) << "EVIOCSFF failed";
        return;
    }

    struct input_event play = {};
    play.type = EV_FF;
    play.code = static_cast<uint16_t>(effect_.id);
    play.value = 1;
    TEMP_FAILURE_RETRY(write(input_fd_, &play, sizeof(play)));
}

void Vibrator::VibrateSysfs(int duration_ms) {
    if (access(kTimedEnableSysfs, W_OK) == 0) {
        if (access(kTimedMultiFreqSysfs, W_OK) == 0) {
            WriteSysfs(kTimedMultiFreqSysfs, "0\n");
        }
        if (access(kTimedIntensitySysfs, W_OK) == 0) {
            WriteSysfs(kTimedIntensitySysfs, "6000\n");
        }
        WriteSysfs(kTimedEnableSysfs, std::to_string(duration_ms) + "\n");
        return;
    }

    if (access(kLedActivateSysfs, W_OK) == 0) {
        WriteSysfs(kLedStateSysfs, "0\n");
        WriteSysfs(kLedDurationSysfs, std::to_string(duration_ms) + "\n");
        WriteSysfs(kLedActivateSysfs, "1\n");
    }
}

void Vibrator::Vibrate(int duration_ms) {
    std::lock_guard<std::mutex> lock(vib_mutex_);
    if (use_inputff_) {
        VibrateInputFf(duration_ms);
    } else {
        VibrateSysfs(duration_ms);
    }
}

void Vibrator::StartRepeating() {
    bool expected = false;
    if (!repeating_.compare_exchange_strong(expected, true)) {
        return;
    }
    if (repeat_thread_.joinable()) {
        repeat_thread_.join();
    }
    repeat_thread_ = std::thread([this]() {
        while (repeating_.load()) {
            Vibrate(150);
            usleep(230000);
            if (!repeating_.load()) break;
            Vibrate(150);
            for (int i = 0; i < 14 && repeating_.load(); i++) {
                usleep(100000);
            }
        }
    });
}

void Vibrator::StopRepeating() {
    repeating_.store(false);
    if (repeat_thread_.joinable()) {
        repeat_thread_.join();
    }
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
