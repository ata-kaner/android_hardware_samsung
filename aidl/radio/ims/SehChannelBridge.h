/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <android/binder_auto_utils.h>
#include <android/binder_ibinder.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::radio::samsung {

struct SecIpcMessage {
    uint8_t mSeq = 0;
    uint8_t aSeq = 0;
    uint8_t mainCmd = 0;
    uint8_t subCmd = 0;
    uint8_t cmdType = 0;
    std::vector<uint8_t> body;
};

// Client bridge to libsec-ril-impl's ISehRadioChannel instances (imsd/imsd2/epdgd/epdgd2).
// Uses libbinder_ndk directly to avoid link-time conflicts with prebuilt
// vendor.samsung.hardware.radio.channel-V1-ndk libraries in device vendor trees.
class SehChannelBridge {
  public:
    using ReceiveCallback = std::function<void(const SecIpcMessage&)>;
    using ConnectedCallback = std::function<void()>;

    SehChannelBridge(std::string instance, ReceiveCallback onReceive,
                     ConnectedCallback onConnected = nullptr);
    ~SehChannelBridge();

    SehChannelBridge(const SehChannelBridge&) = delete;
    SehChannelBridge& operator=(const SehChannelBridge&) = delete;

    void start();
    void stop();

    bool send(uint8_t mainCmd, uint8_t subCmd, uint8_t cmdType,
              const std::vector<uint8_t>& body = {}, uint8_t aSeq = 0);
    bool sendGeneralResponse(const SecIpcMessage& request, uint16_t errorCode);

  private:
    static AIBinder_Class* channelClass();
    static AIBinder_Class* callbackClass();
    static void* onCallbackCreate(void* args);
    static void onCallbackDestroy(void* userData);
    static binder_status_t onCallbackTransact(AIBinder* binder, transaction_code_t code,
                                              const AParcel* in, AParcel* out);
    static void binderDiedThunk(void* cookie);

    void connectLoop();
    bool tryConnect();
    binder_status_t transactSetCallback(AIBinder* channel, AIBinder* callback);
    binder_status_t transactSend(AIBinder* channel, const std::vector<uint8_t>& data);
    void onReceiveRaw(const std::vector<uint8_t>& data);
    void onBinderDied();

    std::string mInstance;
    std::string mServiceName;
    ReceiveCallback mOnReceive;
    ConnectedCallback mOnConnected;

    std::mutex mMutex;
    std::condition_variable mCv;
    ::ndk::SpAIBinder mChannel;
    ::ndk::SpAIBinder mCallbackBinder;
    ::ndk::ScopedAIBinder_DeathRecipient mDeathRecipient;
    uint8_t mNextSeq = 0;
    bool mStarted = false;
    bool mStopping = false;
    std::thread mConnectThread;
};

}  // namespace aidl::android::hardware::radio::samsung
