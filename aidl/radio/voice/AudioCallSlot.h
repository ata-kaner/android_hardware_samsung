/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <mutex>

namespace aidl::android::hardware::radio::samsung {

// Selects the SIM for CS call audio and its voice session. Set before answering
// GET_CURRENT_CALLS, which Telephony waits for before switching audio to IN_CALL.
class AudioCallSlot {
  public:
    class Backend;

    static AudioCallSlot& get();

    // Moves the voice session to the slot, or ends it for -1.
    bool set(int slot, uint64_t generation);

  private:
    AudioCallSlot();
    ~AudioCallSlot();

    Backend* backend();

    std::mutex mMutex;
    std::unique_ptr<Backend> mBackend;
    bool mUseQualcommVsid = false;
    // -2 after a partial update, so that the next one clears both sessions.
    int mSlot = -1;
    uint64_t mGeneration = 0;
};

}  // namespace aidl::android::hardware::radio::samsung
