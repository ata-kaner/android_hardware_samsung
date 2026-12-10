/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/radio/ims/BnRadioIms.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <vector>

#include "common.h"
#include "ims/SehChannelBridge.h"

namespace aidl::android::hardware::radio::samsung {

class RadioIms : public ims::BnRadioIms,
                 public RadioService<ims::IRadioImsResponse, ims::IRadioImsIndication> {
  public:
    explicit RadioIms(RadioSlot& slot);

    void start();

    ::ndk::ScopedAStatus setResponseFunctions(
            const std::shared_ptr<ims::IRadioImsResponse>& response,
            const std::shared_ptr<ims::IRadioImsIndication>& indication) override;

    ::ndk::ScopedAStatus setSrvccCallInfo(int32_t serial,
                                          const std::vector<ims::SrvccCall>& srvccCalls) override;
    ::ndk::ScopedAStatus updateImsRegistrationInfo(
            int32_t serial, const ims::ImsRegistration& imsRegistration) override;
    ::ndk::ScopedAStatus startImsTraffic(int32_t serial, int32_t token,
                                         ims::ImsTrafficType imsTrafficType,
                                         AccessNetwork accessNetworkType,
                                         ims::ImsCall::Direction trafficDirection) override;
    ::ndk::ScopedAStatus stopImsTraffic(int32_t serial, int32_t token) override;
    ::ndk::ScopedAStatus triggerEpsFallback(int32_t serial, ims::EpsFallbackReason reason) override;
    ::ndk::ScopedAStatus sendAnbrQuery(int32_t serial, ims::ImsStreamType mediaType,
                                       ims::ImsStreamDirection direction,
                                       int32_t bitsPerSecond) override;
    ::ndk::ScopedAStatus updateImsCallStatus(int32_t serial,
                                             const std::vector<ims::ImsCall>& imsCalls) override;
    ::ndk::ScopedAStatus updateAllowedServices(
            int32_t serial, const std::vector<ims::ImsService>& imsServices) override;

  private:
    struct ImsPreference {
        uint8_t smsFormat = 0;         // 0=3GPP
        uint8_t enableSmsOverIms = 0;  // 0=off, 1=on
        uint8_t enableSmsWriteUicc = 0;
        uint8_t enableSmsFallback = 0xFF;
        uint8_t eutranDomain = 3;  // 3=IMS PS voice preferred
        uint8_t utranDomain = 1;   // 1=CS voice only
        uint8_t ssDomain = 0;      // 0=PS
        uint8_t ussdDomain = 1;    // 1=CS
        uint8_t eccPreference = 0;
        uint8_t ssCsfb = 0xFF;
        uint8_t imsSupportType = 3;  // 0=none, 1=LTE/NR, 2=WiFi, 3=both
        uint8_t srvccVersion = 10;
        uint8_t supportVolteRoaming = 1;
    };

    struct SsacState {
        uint8_t voiceFactor = 100;
        uint16_t voiceTimeSec = 0;
        uint8_t videoFactor = 100;
        uint16_t videoTimeSec = 0;
    };

    void onChannelConnected();
    void onChannelReceive(const SecIpcMessage& msg);

    std::vector<uint8_t> buildRegistrationBody(const ims::ImsRegistration& reg) const;
    std::vector<uint8_t> buildPreferenceBody(const ImsPreference& pref, uint8_t notiType) const;
    void sendPreference(uint8_t cmdType, uint8_t notiType);

    RadioSlot& mSlot;
    SehChannelBridge mChannel;

    std::mutex mStateMutex;
    std::optional<ims::ImsRegistration> mLastReg;
    ImsPreference mPreference;
    SsacState mSsac;
    bool mPendingPrefNetChange = false;
    std::unordered_set<int32_t> mActiveTrafficTokens;
};

}  // namespace aidl::android::hardware::radio::samsung
