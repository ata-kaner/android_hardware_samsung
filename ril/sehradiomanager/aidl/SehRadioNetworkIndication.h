/*
 * Copyright (C) 2024 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/vendor/samsung/hardware/radio/network/BnSehRadioNetworkIndication.h>

namespace aidl {
namespace vendor {
namespace samsung {
namespace hardware {
namespace radio {
namespace network {
namespace implementation {

class SehRadioNetworkIndication : public BnSehRadioNetworkIndication {
  public:
    ndk::ScopedAStatus acbInfoChanged(SehRadioIndicationType type,
                                      const std::vector<int32_t>& acbInfo) override;
    ndk::ScopedAStatus callDetailsChanged(SehRadioIndicationType type,
                                          const std::vector<SehCallDetails>& callDetails) override;
    ndk::ScopedAStatus csFallback(SehRadioIndicationType type, SehFallBackState state) override;
    ndk::ScopedAStatus currentNetworkScanIsRequested(SehRadioIndicationType type,
                                                     int8_t mode) override;
    ndk::ScopedAStatus eriInfoReceived(SehRadioIndicationType type,
                                       const SehEriInfo& eriInfo) override;
    ndk::ScopedAStatus execute(SehRadioIndicationType type, const std::string& cmd) override;
    ndk::ScopedAStatus extendedRegistrationState(SehRadioIndicationType type,
                                                 const SehExtendedRegStateResult& state) override;
    ndk::ScopedAStatus imsPreferenceChanged(SehRadioIndicationType type,
                                            const std::vector<int32_t>& imsPref) override;
    ndk::ScopedAStatus needTurnOnRadioIndication(SehRadioIndicationType type) override;
    ndk::ScopedAStatus nrBearerAllocationChanged(SehRadioIndicationType type,
                                                 SehBearerStatus status) override;
    ndk::ScopedAStatus nrIconTypeChanged(SehRadioIndicationType type,
                                         SehNrIconType nrIconType) override;
    ndk::ScopedAStatus nrNetworkTypeAdded(SehRadioIndicationType type,
                                          SehEnableStatus status) override;
    ndk::ScopedAStatus roamingNetworkScanIsRequested(SehRadioIndicationType type,
                                                     const std::vector<uint8_t>& scanData) override;
    ndk::ScopedAStatus signalLevelInfoChanged(SehRadioIndicationType type,
                                              const SehSignalBar& signalBarInfo) override;
    ndk::ScopedAStatus vendorConfigurationChanged(
            SehRadioIndicationType type,
            const std::vector<SehVendorConfiguration>& configurations) override;
    ndk::ScopedAStatus cpaiModelUpdateNoti(SehRadioIndicationType type, int32_t state) override;
    ndk::ScopedAStatus cpaiFeatureInfoNoti(SehRadioIndicationType type, int32_t featureId) override;
    ndk::ScopedAStatus cpaiDataGatheringNoti(SehRadioIndicationType type, int32_t featureId,
                                             const std::vector<uint8_t>& data) override;
    ndk::ScopedAStatus cpaiDevAppMessageNoti(SehRadioIndicationType type, int32_t msgId,
                                             int32_t subId,
                                             const std::vector<uint8_t>& data) override;
};

}  // namespace implementation
}  // namespace network
}  // namespace radio
}  // namespace hardware
}  // namespace samsung
}  // namespace vendor
}  // namespace aidl
