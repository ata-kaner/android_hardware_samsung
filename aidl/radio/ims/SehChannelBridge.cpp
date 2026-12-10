/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "RadioSamsungSehChannel"

#include "SehChannelBridge.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_parcel_utils.h>
#include <android/binder_stability.h>
#include <samsung_ril/ims.h>

#include <chrono>

namespace aidl::android::hardware::radio::samsung {

namespace {

constexpr const char* kChannelDescriptor =
        "vendor.samsung.hardware.radio.channel.ISehRadioChannel";
constexpr const char* kCallbackDescriptor =
        "vendor.samsung.hardware.radio.channel.ISehRadioChannelCallback";

constexpr transaction_code_t kTxSetCallback = FIRST_CALL_TRANSACTION + 0;
constexpr transaction_code_t kTxSend = FIRST_CALL_TRANSACTION + 1;
constexpr transaction_code_t kTxReceive = FIRST_CALL_TRANSACTION + 0;
constexpr transaction_code_t kTxGetInterfaceVersion = FIRST_CALL_TRANSACTION + 0x00fffffe;

}  // namespace

AIBinder_Class* SehChannelBridge::channelClass() {
    static AIBinder_Class* clazz = AIBinder_Class_define(
            kChannelDescriptor, &SehChannelBridge::onCallbackCreate,
            &SehChannelBridge::onCallbackDestroy,
            [](AIBinder*, transaction_code_t, const AParcel*, AParcel*) -> binder_status_t {
                return STATUS_UNKNOWN_TRANSACTION;
            });
    return clazz;
}

AIBinder_Class* SehChannelBridge::callbackClass() {
    static AIBinder_Class* clazz = AIBinder_Class_define(
            kCallbackDescriptor, &SehChannelBridge::onCallbackCreate,
            &SehChannelBridge::onCallbackDestroy, &SehChannelBridge::onCallbackTransact);
    return clazz;
}

void* SehChannelBridge::onCallbackCreate(void* args) {
    return args;
}

void SehChannelBridge::onCallbackDestroy(void* /*userData*/) {}

binder_status_t SehChannelBridge::onCallbackTransact(AIBinder* binder, transaction_code_t code,
                                                     const AParcel* in, AParcel* out) {
    auto* self = static_cast<SehChannelBridge*>(AIBinder_getUserData(binder));
    if (self == nullptr) {
        return STATUS_UNEXPECTED_NULL;
    }

    switch (code) {
        case kTxReceive: {
            std::vector<uint8_t> data;
            const binder_status_t status = ::ndk::AParcel_readVector(in, &data);
            if (status != STATUS_OK) {
                return status;
            }
            self->onReceiveRaw(data);
            return STATUS_OK;
        }
        case kTxGetInterfaceVersion: {
            const ::ndk::ScopedAStatus okStatus = ::ndk::ScopedAStatus::ok();
            binder_status_t status = AParcel_writeStatusHeader(out, okStatus.get());
            if (status != STATUS_OK) {
                return status;
            }
            return AParcel_writeInt32(out, 1);
        }
        default:
            return STATUS_UNKNOWN_TRANSACTION;
    }
}

SehChannelBridge::SehChannelBridge(std::string instance, ReceiveCallback onReceive,
                                   ConnectedCallback onConnected)
    : mInstance(std::move(instance)),
      mServiceName(std::string(kChannelDescriptor) + "/" + mInstance),
      mOnReceive(std::move(onReceive)),
      mOnConnected(std::move(onConnected)),
      mCallbackBinder(AIBinder_new(callbackClass(), this)),
      mDeathRecipient(AIBinder_DeathRecipient_new(&SehChannelBridge::binderDiedThunk)) {
    if (mCallbackBinder.get() != nullptr) {
        AIBinder_markVintfStability(mCallbackBinder.get());
    }
}

SehChannelBridge::~SehChannelBridge() {
    stop();
}

void SehChannelBridge::start() {
    std::lock_guard lock(mMutex);
    if (mStarted) {
        return;
    }
    if (!AServiceManager_isDeclared(mServiceName.c_str())) {
        LOG(INFO) << mServiceName << " is not declared, skipping bridge";
        return;
    }
    mStarted = true;
    mStopping = false;
    mConnectThread = std::thread(&SehChannelBridge::connectLoop, this);
}

void SehChannelBridge::stop() {
    ::ndk::SpAIBinder channel;
    {
        std::lock_guard lock(mMutex);
        if (!mStarted) {
            return;
        }
        mStopping = true;
        channel = std::move(mChannel);
        mCv.notify_all();
    }
    if (mConnectThread.joinable()) {
        mConnectThread.join();
    }
    if (channel.get() != nullptr) {
        AIBinder_unlinkToDeath(channel.get(), mDeathRecipient.get(), this);
        transactSetCallback(channel.get(), nullptr);
    }
    std::lock_guard lock(mMutex);
    mStarted = false;
}

void SehChannelBridge::connectLoop() {
    while (true) {
        {
            std::unique_lock lock(mMutex);
            mCv.wait(lock, [this] { return mStopping || mChannel.get() == nullptr; });
            if (mStopping) {
                return;
            }
        }

        if (!tryConnect()) {
            std::unique_lock lock(mMutex);
            mCv.wait_for(lock, std::chrono::milliseconds(500), [this] { return mStopping; });
            if (mStopping) {
                return;
            }
        }
    }
}

bool SehChannelBridge::tryConnect() {
    {
        std::lock_guard lock(mMutex);
        if (mStopping) {
            return false;
        }
        if (mChannel.get() != nullptr) {
            return true;
        }
    }

    ::ndk::SpAIBinder binder(AServiceManager_checkService(mServiceName.c_str()));
    if (binder.get() == nullptr) {
        return false;
    }
    if (AIBinder_isRemote(binder.get()) && !AIBinder_associateClass(binder.get(), channelClass())) {
        LOG(WARNING) << mInstance << ": failed to associate ISehRadioChannel class";
        return false;
    }

    AIBinder_linkToDeath(binder.get(), mDeathRecipient.get(), this);
    const binder_status_t status = transactSetCallback(binder.get(), mCallbackBinder.get());
    if (status != STATUS_OK) {
        LOG(WARNING) << mInstance << ": setCallback failed: " << status;
        AIBinder_unlinkToDeath(binder.get(), mDeathRecipient.get(), this);
        return false;
    }

    ConnectedCallback onConnected;
    {
        std::lock_guard lock(mMutex);
        if (mStopping) {
            AIBinder_unlinkToDeath(binder.get(), mDeathRecipient.get(), this);
            return false;
        }
        mChannel = std::move(binder);
        onConnected = mOnConnected;
    }

    LOG(INFO) << mInstance << ": connected to " << mServiceName;
    if (onConnected) {
        onConnected();
    }
    return true;
}

binder_status_t SehChannelBridge::transactSetCallback(AIBinder* channel, AIBinder* callback) {
    AParcel* in = nullptr;
    AParcel* out = nullptr;
    binder_status_t status = AIBinder_prepareTransaction(channel, &in);
    if (status != STATUS_OK) {
        return status;
    }
    status = AParcel_writeStrongBinder(in, callback);
    if (status == STATUS_OK) {
        status = AIBinder_transact(channel, kTxSetCallback, &in, &out, FLAG_ONEWAY);
    } else {
        AParcel_delete(in);
    }
    if (out != nullptr) {
        AParcel_delete(out);
    }
    return status;
}

binder_status_t SehChannelBridge::transactSend(AIBinder* channel,
                                               const std::vector<uint8_t>& data) {
    AParcel* in = nullptr;
    AParcel* out = nullptr;
    binder_status_t status = AIBinder_prepareTransaction(channel, &in);
    if (status != STATUS_OK) {
        return status;
    }
    status = ::ndk::AParcel_writeVector(in, data);
    if (status == STATUS_OK) {
        status = AIBinder_transact(channel, kTxSend, &in, &out, FLAG_ONEWAY);
    } else {
        AParcel_delete(in);
    }
    if (out != nullptr) {
        AParcel_delete(out);
    }
    return status;
}

bool SehChannelBridge::send(uint8_t mainCmd, uint8_t subCmd, uint8_t cmdType,
                            const std::vector<uint8_t>& body, uint8_t aSeq) {
    ::ndk::SpAIBinder channel;
    uint8_t mSeq = 0;
    {
        std::lock_guard lock(mMutex);
        channel = mChannel;
        mSeq = mNextSeq++;
    }
    if (channel.get() == nullptr) {
        if (!tryConnect()) {
            LOG(WARNING) << mInstance << ": channel unavailable for cmd " << std::hex
                         << static_cast<int>(mainCmd) << '/' << static_cast<int>(subCmd);
            return false;
        }
        std::lock_guard lock(mMutex);
        channel = mChannel;
        if (channel.get() == nullptr) {
            return false;
        }
    }

    const size_t totalLen = sec_ipc::kHeaderSize + body.size();
    std::vector<uint8_t> frame;
    frame.reserve(totalLen);
    frame.push_back(static_cast<uint8_t>(totalLen & 0xFF));
    frame.push_back(static_cast<uint8_t>((totalLen >> 8) & 0xFF));
    frame.push_back(mSeq);
    frame.push_back(aSeq);
    frame.push_back(mainCmd);
    frame.push_back(subCmd);
    frame.push_back(cmdType);
    frame.insert(frame.end(), body.begin(), body.end());

    const binder_status_t status = transactSend(channel.get(), frame);
    if (status != STATUS_OK) {
        LOG(WARNING) << mInstance << ": send failed: " << status;
        onBinderDied();
        return false;
    }
    return true;
}

bool SehChannelBridge::sendGeneralResponse(const SecIpcMessage& request, uint16_t errorCode) {
    const std::vector<uint8_t> body = {
            request.mainCmd,
            request.subCmd,
            request.cmdType,
            static_cast<uint8_t>(errorCode & 0xFF),
            static_cast<uint8_t>((errorCode >> 8) & 0xFF),
    };
    return send(sec_ipc::kMainGen, sec_ipc::kGenPhoneRes, sec_ipc::kCmdResp, body, request.mSeq);
}

void SehChannelBridge::onReceiveRaw(const std::vector<uint8_t>& data) {
    if (data.size() < sec_ipc::kHeaderSize) {
        LOG(WARNING) << mInstance << ": short IPC frame (" << data.size() << " bytes)";
        return;
    }

    const size_t frameLen = static_cast<size_t>(data[0]) | (static_cast<size_t>(data[1]) << 8);
    if (frameLen < sec_ipc::kHeaderSize || frameLen > data.size()) {
        LOG(WARNING) << mInstance << ": invalid IPC frame length " << frameLen << " (got "
                     << data.size() << " bytes)";
        return;
    }

    SecIpcMessage msg;
    msg.mSeq = data[2];
    msg.aSeq = data[3];
    msg.mainCmd = data[4];
    msg.subCmd = data[5];
    msg.cmdType = data[6];
    if (frameLen > sec_ipc::kHeaderSize) {
        msg.body.assign(data.begin() + sec_ipc::kHeaderSize, data.begin() + frameLen);
    }

    if (mOnReceive) {
        mOnReceive(msg);
    }
}

void SehChannelBridge::onBinderDied() {
    LOG(WARNING) << mInstance << ": ISehRadioChannel binder died, scheduling reconnect";
    std::lock_guard lock(mMutex);
    mChannel.set(nullptr);
    mCv.notify_all();
}

void SehChannelBridge::binderDiedThunk(void* cookie) {
    static_cast<SehChannelBridge*>(cookie)->onBinderDied();
}

}  // namespace aidl::android::hardware::radio::samsung
