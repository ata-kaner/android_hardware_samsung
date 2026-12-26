/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <linux/input.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace hardware {
namespace samsung {
namespace health {

class Vibrator {
  public:
    Vibrator();
    ~Vibrator();

    void Init();
    void Vibrate(int duration_ms);
    void StartRepeating();
    void StopRepeating();

  private:
    bool DetectInputFf();
    void WaitFirmwareLoad();
    void VibrateInputFf(int duration_ms);
    void VibrateSysfs(int duration_ms);

    std::string input_path_;
    int input_fd_ = -1;
    bool use_inputff_ = false;
    bool common_inputff_ = false;
    struct ff_effect effect_ = {};
    int16_t custom_data_[2] = {};

    std::mutex vib_mutex_;
    std::atomic<bool> repeating_{false};
    std::thread repeat_thread_;
};

}  // namespace health
}  // namespace samsung
}  // namespace hardware
