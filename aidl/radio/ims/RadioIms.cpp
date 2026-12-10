/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "RadioSamsungIms"

#include "RadioIms.h"

#include <samsung_ril/ims.h>

#include <algorithm>

#include "RadioSlot.h"

using ::ndk::ScopedAStatus;

namespace aidl::android::hardware::radio::samsung {

namespace {

std::string imsdInstance(RIL_SOCKET_ID socket) {
    return socket == RIL_SOCKET_1 ? "imsd" : "imsd" + std::to_string(socket + 1);
}

uint8_t toSamsungRegiRat(AccessNetwork accessNetwork) {
    switch (accessNetwork) {
        case AccessNetwork::EUTRAN:
            return 13;  // NETWORK_TYPE_LTE
        case AccessNetwork::NGRAN:
            return 20;  // NETWORK_TYPE_NR
        case AccessNetwork::IWLAN:
            return 18;  // NETWORK_TYPE_IWLAN
        default:
            return 0;
    }
}

uint8_t toSamsungFeatureMask(int32_t capabilities) {
    uint8_t mask = 0;
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_VOICE) {
        mask |= 0x01;
    }
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_SMS) {
        mask |= 0x02;
    }
    if (capabilities & ims::ImsRegistration::IMS_RCS_CAPABILITIES) {
        mask |= 0x04;
    }
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_VIDEO) {
        mask |= 0x08;
    }
    return mask;
}

uint8_t toSamsungFeatureTag(int32_t capabilities) {
    uint8_t tag = 0;
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_VOICE) {
        tag |= 0x04 | 0x10;  // volte | mmtel
    }
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_SMS) {
        tag |= 0x02;  // smsip
    }
    if (capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_VIDEO) {
        tag |= 0x08 | 0x10;  // video | mmtel
    }
    return tag;
}

int32_t toSamsungCallState(ims::ImsCall::CallState state) {
    switch (state) {
        case ims::ImsCall::CallState::ACTIVE:
            return 0;
        case ims::ImsCall::CallState::HOLDING:
            return 1;
        case ims::ImsCall::CallState::DIALING:
            return 2;
        case ims::ImsCall::CallState::ALERTING:
            return 3;
        case ims::ImsCall::CallState::INCOMING:
            return 4;
        case ims::ImsCall::CallState::WAITING:
            return 5;
        case ims::ImsCall::CallState::DISCONNECTING:
        case ims::ImsCall::CallState::DISCONNECTED:
            return -1;
    }
    return -1;
}

ims::ImsDeregistrationReason toDeregistrationReason(uint8_t secReason) {
    switch (secReason) {
        case 5:
            return ims::ImsDeregistrationReason::REASON_ALLOWED_NETWORK_TYPES_CHANGED;
        case 12:
        case 13:
            return ims::ImsDeregistrationReason::REASON_SIM_REFRESH;
        default:
            return ims::ImsDeregistrationReason::REASON_SIM_REMOVED;
    }
}

}  // namespace

RadioIms::RadioIms(RadioSlot& slot)
    : mSlot(slot),
      mChannel(
              imsdInstance(slot.socket()),
              [this](const SecIpcMessage& msg) { onChannelReceive(msg); },
              [this]() { onChannelConnected(); }) {}

void RadioIms::start() {
    mChannel.start();
}

ScopedAStatus RadioIms::setResponseFunctions(
        const std::shared_ptr<ims::IRadioImsResponse>& response,
        const std::shared_ptr<ims::IRadioImsIndication>& indication) {
    LOG(DEBUG) << mSlot.instance() << ": " << __func__;
    setCallbacks(response, indication);
    return ok();
}

ScopedAStatus RadioIms::setSrvccCallInfo(int32_t serial,
                                         const std::vector<ims::SrvccCall>& srvccCalls) {
    LOG_CALL << " count=" << srvccCalls.size();
    SecOemImsCallList list = {};
    std::vector<std::string> numbers;
    numbers.reserve(std::min<size_t>(srvccCalls.size(), kSecMaxImsCalls));

    for (const auto& call : srvccCalls) {
        if (list.count >= kSecMaxImsCalls) {
            break;
        }
        int32_t type = SEC_IMS_CALL_TYPE_VOICE;
        if (call.callType == ims::SrvccCall::CallType::EMERGENCY) {
            type |= SEC_IMS_CALL_TYPE_EMERGENCY;
        }
        if (call.ringbackToneType == ims::SrvccCall::ToneType::NETWORK) {
            type |= SEC_IMS_CALL_TYPE_REMOTE_RINGBACK;
        }
        numbers.push_back(call.number);
        list.calls[list.count++] = {
                .state = call.callState,
                .type = type,
                .isMT = call.isMT ? 1 : 0,
                .isMpty = call.isMpty ? 1 : 0,
                .number = const_cast<char*>(numbers.back().c_str()),
        };
    }

    mSlot.request(SEC_REQUEST_OEM_SET_IMS_CALL_LIST, &list, sizeof(list),
                  statusResponse(serial, &ims::IRadioImsResponse::setSrvccCallInfoResponse));
    return ok();
}

ScopedAStatus RadioIms::updateImsRegistrationInfo(int32_t serial,
                                                  const ims::ImsRegistration& imsRegistration) {
    LOG_CALL << " regState=" << static_cast<int>(imsRegistration.regState)
             << " access=" << static_cast<int>(imsRegistration.accessNetworkType)
             << " caps=0x" << std::hex << imsRegistration.capabilities;

    const bool registered = imsRegistration.regState == ims::ImsRegistrationState::REGISTERED;
    bool completePrefNetChange = false;
    {
        std::lock_guard lock(mStateMutex);
        mLastReg = imsRegistration;
        mPreference.enableSmsOverIms =
                (registered &&
                 (imsRegistration.capabilities & ims::ImsRegistration::IMS_MMTEL_CAPABILITY_SMS))
                        ? 1
                        : 0;
        if (!registered && mPendingPrefNetChange) {
            mPendingPrefNetChange = false;
            completePrefNetChange = true;
        }
    }

    const auto body = buildRegistrationBody(imsRegistration);
    mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilRegistration, sec_ipc::kCmdNoti, body);

    if (registered) {
        sendPreference(sec_ipc::kCmdNoti, 3 /* PREF_REGISTRATION_DONE */);
    } else if (completePrefNetChange) {
        mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilChangePreferredNetworkType,
                      sec_ipc::kCmdNoti);
    }

    if (const auto response = respond()) {
        response->updateImsRegistrationInfoResponse(responseInfo(serial, RadioError::NONE));
    }
    return ok();
}

ScopedAStatus RadioIms::startImsTraffic(int32_t serial, int32_t token,
                                        ims::ImsTrafficType imsTrafficType,
                                        AccessNetwork accessNetworkType,
                                        ims::ImsCall::Direction trafficDirection) {
    LOG_CALL << " token=" << token << " type=" << static_cast<int>(imsTrafficType)
             << " access=" << static_cast<int>(accessNetworkType)
             << " dir=" << static_cast<int>(trafficDirection);

    std::optional<ims::ConnectionFailureInfo> failure;
    {
        std::lock_guard lock(mStateMutex);
        if (accessNetworkType != AccessNetwork::IWLAN &&
            trafficDirection == ims::ImsCall::Direction::OUTGOING) {
            if (imsTrafficType == ims::ImsTrafficType::VOICE && mSsac.voiceFactor == 0 &&
                mSsac.voiceTimeSec > 0) {
                failure = ims::ConnectionFailureInfo{
                        .failureReason =
                                ims::ConnectionFailureInfo::ConnectionFailureReason::
                                        REASON_ACCESS_CLASS_BARRED,
                        .causeCode = 0,
                        .waitTimeMillis = mSsac.voiceTimeSec * 1000,
                };
            } else if (imsTrafficType == ims::ImsTrafficType::VIDEO && mSsac.videoFactor == 0 &&
                       mSsac.videoTimeSec > 0) {
                failure = ims::ConnectionFailureInfo{
                        .failureReason =
                                ims::ConnectionFailureInfo::ConnectionFailureReason::
                                        REASON_ACCESS_CLASS_BARRED,
                        .causeCode = 0,
                        .waitTimeMillis = mSsac.videoTimeSec * 1000,
                };
            }
        }
        if (!failure.has_value()) {
            mActiveTrafficTokens.insert(token);
        }
    }

    if (const auto response = respond()) {
        response->startImsTrafficResponse(responseInfo(serial, RadioError::NONE), failure);
    }
    return ok();
}

ScopedAStatus RadioIms::stopImsTraffic(int32_t serial, int32_t token) {
    LOG_CALL << " token=" << token;
    {
        std::lock_guard lock(mStateMutex);
        mActiveTrafficTokens.erase(token);
    }
    if (const auto response = respond()) {
        response->stopImsTrafficResponse(responseInfo(serial, RadioError::NONE));
    }
    return ok();
}

ScopedAStatus RadioIms::triggerEpsFallback(int32_t serial, ims::EpsFallbackReason reason) {
    LOG_CALL << " reason=" << static_cast<int>(reason);
    mSlot.request(RIL_REQUEST_OEM_HOOK_RAW, sec_ipc::kOemEpsFallbackPayload,
                  sizeof(sec_ipc::kOemEpsFallbackPayload),
                  statusResponse(serial, &ims::IRadioImsResponse::triggerEpsFallbackResponse));
    return ok();
}

ScopedAStatus RadioIms::sendAnbrQuery(int32_t serial, ims::ImsStreamType mediaType,
                                      ims::ImsStreamDirection direction, int32_t bitsPerSecond) {
    LOG_NOT_SUPPORTED;
    if (const auto response = respond()) {
        response->sendAnbrQueryResponse(notSupported(serial));
    }
    return ok();
}

ScopedAStatus RadioIms::updateImsCallStatus(int32_t serial,
                                            const std::vector<ims::ImsCall>& imsCalls) {
    LOG_CALL << " count=" << imsCalls.size();
    SecOemImsCallList list = {};
    static char kEmptyNumber[] = "";

    for (const auto& call : imsCalls) {
        if (list.count >= kSecMaxImsCalls) {
            break;
        }
        const int32_t state = toSamsungCallState(call.callState);
        if (state < 0) {
            continue;
        }
        int32_t type = SEC_IMS_CALL_TYPE_VOICE;
        if (call.callType == ims::ImsCall::CallType::EMERGENCY) {
            type |= SEC_IMS_CALL_TYPE_EMERGENCY;
        }
        if (call.accessNetwork == AccessNetwork::IWLAN) {
            type |= SEC_IMS_CALL_TYPE_WIFI;
        }
        list.calls[list.count++] = {
                .state = state,
                .type = type,
                .isMT = call.direction == ims::ImsCall::Direction::INCOMING ? 1 : 0,
                .isMpty = 0,
                .number = kEmptyNumber,
        };
    }

    mSlot.request(SEC_REQUEST_OEM_SET_IMS_CALL_LIST, &list, sizeof(list),
                  statusResponse(serial, &ims::IRadioImsResponse::updateImsCallStatusResponse));
    return ok();
}

ScopedAStatus RadioIms::updateAllowedServices(int32_t serial,
                                              const std::vector<ims::ImsService>& imsServices) {
    LOG_CALL << " count=" << imsServices.size();
    bool allowCellular = false;
    bool allowWifi = false;
    bool allowRoaming = false;

    for (const auto& service : imsServices) {
        switch (service.serviceType) {
            case ims::ImsServiceType::VOLTE:
            case ims::ImsServiceType::VONR:
                allowCellular = true;
                if (service.roamingType == ims::ImsService::RoamingType::ANY) {
                    allowRoaming = true;
                }
                break;
            case ims::ImsServiceType::VOWIFI:
                allowWifi = true;
                break;
            case ims::ImsServiceType::INVALID:
                break;
        }
    }

    {
        std::lock_guard lock(mStateMutex);
        mPreference.imsSupportType = static_cast<uint8_t>((allowCellular ? 1 : 0) |
                                                          (allowWifi ? 2 : 0));
        mPreference.eutranDomain = allowCellular ? 3 : 1;
        mPreference.supportVolteRoaming = allowRoaming ? 1 : 0;
    }

    sendPreference(sec_ipc::kCmdNoti, 2 /* PREF_SETTING_CHANGED */);

    if (const auto response = respond()) {
        response->updateAllowedServicesResponse(responseInfo(serial, RadioError::NONE));
    }
    return ok();
}

void RadioIms::onChannelConnected() {
    mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilConnected, sec_ipc::kCmdNoti);

    std::optional<ims::ImsRegistration> lastReg;
    {
        std::lock_guard lock(mStateMutex);
        lastReg = mLastReg;
    }
    if (lastReg.has_value()) {
        const auto body = buildRegistrationBody(*lastReg);
        mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilRegistration, sec_ipc::kCmdNoti, body);
    }
    sendPreference(sec_ipc::kCmdNoti, 2 /* PREF_SETTING_CHANGED */);
}

void RadioIms::onChannelReceive(const SecIpcMessage& msg) {
    if (msg.mainCmd != sec_ipc::kMainIil) {
        return;
    }

    switch (msg.subCmd) {
        case sec_ipc::kIilSetDeregistration: {
            mChannel.sendGeneralResponse(msg, sec_ipc::kGenErrNone);
            const uint8_t reason = msg.body.empty() ? 0 : msg.body[0];
            LOG(INFO) << mSlot.instance()
                      << ": modem requested IMS deregistration, reason=" << static_cast<int>(reason);
            if (const auto indication = indicate()) {
                indication->triggerImsDeregistration(kUnsolicited, toDeregistrationReason(reason));
            }
            break;
        }
        case sec_ipc::kIilChangePreferredNetworkType: {
            mChannel.sendGeneralResponse(msg, sec_ipc::kGenErrNone);
            bool registered = false;
            {
                std::lock_guard lock(mStateMutex);
                registered = mLastReg.has_value() &&
                             mLastReg->regState == ims::ImsRegistrationState::REGISTERED;
                if (registered) {
                    mPendingPrefNetChange = true;
                }
            }
            if (registered) {
                if (const auto indication = indicate()) {
                    indication->triggerImsDeregistration(
                            kUnsolicited,
                            ims::ImsDeregistrationReason::REASON_ALLOWED_NETWORK_TYPES_CHANGED);
                } else {
                    {
                        std::lock_guard lock(mStateMutex);
                        mPendingPrefNetChange = false;
                    }
                    mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilChangePreferredNetworkType,
                                  sec_ipc::kCmdNoti);
                }
            } else {
                mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilChangePreferredNetworkType,
                              sec_ipc::kCmdNoti);
            }
            break;
        }
        case sec_ipc::kIilSsacInfo: {
            if (msg.body.size() >= 6) {
                std::lock_guard lock(mStateMutex);
                mSsac.voiceFactor = msg.body[0];
                mSsac.voiceTimeSec =
                        static_cast<uint16_t>(msg.body[1] | (static_cast<uint16_t>(msg.body[2]) << 8));
                mSsac.videoFactor = msg.body[3];
                mSsac.videoTimeSec =
                        static_cast<uint16_t>(msg.body[4] | (static_cast<uint16_t>(msg.body[5]) << 8));
                LOG(DEBUG) << mSlot.instance()
                           << ": SSAC voice=" << static_cast<int>(mSsac.voiceFactor) << "/"
                           << mSsac.voiceTimeSec << "s video=" << static_cast<int>(mSsac.videoFactor)
                           << "/" << mSsac.videoTimeSec << "s";
            }
            break;
        }
        case sec_ipc::kIilPreference: {
            if (msg.cmdType == sec_ipc::kCmdGet) {
                sendPreference(sec_ipc::kCmdResp, 0);
            }
            break;
        }
        case sec_ipc::kIilImsSupportState: {
            mChannel.sendGeneralResponse(msg, sec_ipc::kGenErrNone);
            break;
        }
        default:
            LOG(VERBOSE) << mSlot.instance() << ": ignoring IIL subCmd 0x" << std::hex
                         << static_cast<int>(msg.subCmd);
            break;
    }
}

std::vector<uint8_t> RadioIms::buildRegistrationBody(const ims::ImsRegistration& reg) const {
    std::vector<uint8_t> body(sec_ipc::kIilRegistrationBodySize, 0);
    const bool registered = reg.regState == ims::ImsRegistrationState::REGISTERED;
    const bool isWifi = reg.accessNetworkType == AccessNetwork::IWLAN;

    body[0] = registered ? 1 : 0;
    body[1] = registered ? toSamsungFeatureMask(reg.capabilities) : 0;
    body[2] = isWifi ? 1 : 0;  // NET_TYPE_WIFI : NET_TYPE_MOBILE
    body[3] = registered ? toSamsungFeatureTag(reg.capabilities) : 0;
    body[4] = 0;  // ecmp
    body[5] = isWifi ? 1 : 0;  // epdgMode
    body[267] = toSamsungRegiRat(reg.accessNetworkType);
    return body;
}

std::vector<uint8_t> RadioIms::buildPreferenceBody(const ImsPreference& pref,
                                                   uint8_t notiType) const {
    return {
            pref.smsFormat,
            pref.enableSmsOverIms,
            pref.enableSmsWriteUicc,
            pref.enableSmsFallback,
            pref.eutranDomain,
            pref.utranDomain,
            pref.ssDomain,
            pref.ussdDomain,
            pref.eccPreference,
            pref.ssCsfb,
            pref.imsSupportType,
            pref.srvccVersion,
            pref.supportVolteRoaming,
            notiType,
    };
}

void RadioIms::sendPreference(uint8_t cmdType, uint8_t notiType) {
    ImsPreference pref;
    {
        std::lock_guard lock(mStateMutex);
        pref = mPreference;
    }
    mChannel.send(sec_ipc::kMainIil, sec_ipc::kIilPreference, cmdType,
                  buildPreferenceBody(pref, notiType));
}

}  // namespace aidl::android::hardware::radio::samsung
