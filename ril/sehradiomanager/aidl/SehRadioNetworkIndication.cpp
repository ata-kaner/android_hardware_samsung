/*
 * Copyright (C) 2024 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SehRadioNetworkIndication"

// #define DEBUG

#include "SehRadioNetworkIndication.h"

#include <android-base/logging.h>

namespace aidl {
namespace vendor {
namespace samsung {
namespace hardware {
namespace radio {
namespace network {
namespace implementation {

void l(std::string line) {
#ifdef DEBUG
    LOG(INFO) << line;
#endif
}

ndk::ScopedAStatus SehRadioNetworkIndication::acbInfoChanged(SehRadioIndicationType type,
                                                             const std::vector<int32_t>& acbInfo) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::callDetailsChanged(
        SehRadioIndicationType type, const std::vector<SehCallDetails>& callDetails) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::csFallback(SehRadioIndicationType type,
                                                         SehFallBackState state) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::currentNetworkScanIsRequested(
        SehRadioIndicationType type, int8_t mode) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::eriInfoReceived(SehRadioIndicationType type,
                                                              const SehEriInfo& eriInfo) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::execute(SehRadioIndicationType type,
                                                      const std::string& cmd) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::extendedRegistrationState(
        SehRadioIndicationType type, const SehExtendedRegStateResult& state) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::imsPreferenceChanged(
        SehRadioIndicationType type, const std::vector<int32_t>& imsPref) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::needTurnOnRadioIndication(
        SehRadioIndicationType type) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::nrBearerAllocationChanged(
        SehRadioIndicationType type, SehBearerStatus status) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::nrIconTypeChanged(SehRadioIndicationType type,
                                                                SehNrIconType nrIconType) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::nrNetworkTypeAdded(SehRadioIndicationType type,
                                                                 SehEnableStatus status) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::roamingNetworkScanIsRequested(
        SehRadioIndicationType type, const std::vector<uint8_t>& scanData) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::signalLevelInfoChanged(
        SehRadioIndicationType type, const SehSignalBar& signalBarInfo) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::vendorConfigurationChanged(
        SehRadioIndicationType type, const std::vector<SehVendorConfiguration>& configurations) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::cpaiModelUpdateNoti(SehRadioIndicationType type,
                                                                  int32_t state) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::cpaiFeatureInfoNoti(SehRadioIndicationType type,
                                                                  int32_t featureId) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::cpaiDataGatheringNoti(
        SehRadioIndicationType type, int32_t featureId, const std::vector<uint8_t>& data) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus SehRadioNetworkIndication::cpaiDevAppMessageNoti(
        SehRadioIndicationType type, int32_t msgId, int32_t subId,
        const std::vector<uint8_t>& data) {
    l(__func__);
    return ndk::ScopedAStatus::ok();
}

}  // namespace implementation
}  // namespace network
}  // namespace radio
}  // namespace hardware
}  // namespace samsung
}  // namespace vendor
}  // namespace aidl
