/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "RadioSamsungVoice"

#include "voice/AudioCallSlot.h"

#include <aidl/android/hardware/audio/core/IModule.h>
#include <aidl/android/hardware/audio/core/VendorParameter.h>
#include <aidl/android/media/audio/IHalAdapterVendorExtension.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/hardware/audio/7.0/IDevicesFactory.h>
#include <android/hardware/audio/7.0/IPrimaryDevice.h>

#include <array>
#include <initializer_list>
#include <string>
#include <vector>

namespace aidl::android::hardware::radio::samsung {

namespace {

using ::aidl::android::hardware::audio::core::IModule;
using ::aidl::android::hardware::audio::core::VendorParameter;
using ::aidl::android::media::audio::IHalAdapterVendorExtension;
using ::android::sp;
using ::android::hardware::hidl_vec;
using ::android::hardware::audio::V7_0::IDevice;
using ::android::hardware::audio::V7_0::IDevicesFactory;
using ::android::hardware::audio::V7_0::IPrimaryDevice;
using ::android::hardware::audio::V7_0::ParameterValue;
using ::android::hardware::audio::V7_0::Result;

struct AudioParam {
    const char* key;
    const char* value;
};

bool isQualcommPlatform() {
    const auto soc = ::android::base::GetProperty("ro.soc.manufacturer", "");
    if (!soc.empty()) {
        return soc == "QTI" || soc == "Qualcomm";
    }
    const auto hw = ::android::base::GetProperty("ro.hardware", "");
    if (!hw.empty()) {
        return hw == "qcom";
    }
    return ::android::base::GetProperty("ro.boot.hardware", "") == "qcom";
}

}  // namespace

class AudioCallSlot::Backend {
  public:
    virtual ~Backend() = default;
    virtual bool setParameters(std::initializer_list<AudioParam> parameters) = 0;
};

namespace {

class HidlAudioBackend final : public AudioCallSlot::Backend {
  public:
    bool setParameters(std::initializer_list<AudioParam> parameters) override {
        hidl_vec<ParameterValue> hidlParams(parameters.size());
        size_t index = 0;
        for (const auto& param : parameters) {
            hidlParams[index++] = {param.key, param.value};
        }
        // The audio HAL may have restarted.
        for (int attempt = 0; attempt < 2; attempt++) {
            const auto dev = device();
            if (dev == nullptr) {
                return false;
            }
            const auto ret = dev->setParameters({}, hidlParams);
            if (ret.isOk()) {
                if (ret != Result::OK) {
                    LOG(ERROR) << "Failed to set " << hidlParams[0].key << ": "
                               << toString(Result(ret));
                }
                return ret == Result::OK;
            }
            LOG(WARNING) << "Audio HAL call failed: " << ret.description();
            mDevice = nullptr;
        }
        return false;
    }

  private:
    sp<IDevice> device() {
        if (mDevice != nullptr) {
            return mDevice;
        }
        // Don't hold up the call list on the audio HAL.
        const auto factory = IDevicesFactory::tryGetService();
        if (factory == nullptr) {
            LOG(ERROR) << "Audio HAL not available";
            return nullptr;
        }
        const auto ret = factory->openPrimaryDevice([this](Result result,
                                                           const sp<IPrimaryDevice>& primary) {
            if (result == Result::OK) {
                mDevice = primary;
            } else {
                LOG(ERROR) << "Failed to open the primary audio device: " << toString(result);
            }
        });
        if (!ret.isOk()) {
            LOG(ERROR) << "Failed to open the primary audio device: " << ret.description();
        }
        return mDevice;
    }

    sp<IDevice> mDevice;
};

class AidlAudioBackend final : public AudioCallSlot::Backend {
  public:
    bool setParameters(std::initializer_list<AudioParam> parameters) override {
        std::string kvPairs;
        for (const auto& param : parameters) {
            if (!kvPairs.empty()) {
                kvPairs.push_back(';');
            }
            kvPairs.append(param.key);
            kvPairs.push_back('=');
            kvPairs.append(param.value);
        }

        const auto scope = IHalAdapterVendorExtension::ParameterScope{
                .scope = IHalAdapterVendorExtension::ScopeType::MODULE,
                .instanceName = "default",
        };

        for (int attempt = 0; attempt < 2; attempt++) {
            const auto mod = module();
            const auto ext = vendorExtension();
            if (mod == nullptr || ext == nullptr) {
                return false;
            }

            std::vector<VendorParameter> syncParams;
            std::vector<VendorParameter> asyncParams;
            const auto parseStatus =
                    ext->parseVendorParameters(scope, kvPairs, &syncParams, &asyncParams);
            if (!parseStatus.isOk()) {
                if (parseStatus.getStatus() == STATUS_DEAD_OBJECT) {
                    LOG(WARNING) << "Audio vendor extension died, retrying";
                    mVendorExt.reset();
                    continue;
                }
                LOG(WARNING) << "Failed to parse audio vendor parameters (" << kvPairs
                             << "): " << parseStatus.getDescription();
                return false;
            }

            bool dead = false;
            if (!syncParams.empty()) {
                const auto status = mod->setVendorParameters(syncParams, false);
                if (!status.isOk()) {
                    if (status.getStatus() == STATUS_DEAD_OBJECT) {
                        dead = true;
                    } else {
                        LOG(ERROR) << "Failed to set sync audio vendor parameters (" << kvPairs
                                   << "): " << status.getDescription();
                        return false;
                    }
                }
            }
            if (!dead && !asyncParams.empty()) {
                const auto status = mod->setVendorParameters(asyncParams, true);
                if (!status.isOk()) {
                    if (status.getStatus() == STATUS_DEAD_OBJECT) {
                        dead = true;
                    } else {
                        LOG(ERROR) << "Failed to set async audio vendor parameters (" << kvPairs
                                   << "): " << status.getDescription();
                        return false;
                    }
                }
            }
            if (dead) {
                LOG(WARNING) << "AIDL audio HAL died, retrying";
                mModule.reset();
                continue;
            }
            return true;
        }
        return false;
    }

  private:
    std::shared_ptr<IModule> module() {
        if (mModule != nullptr && AIBinder_isAlive(mModule->asBinder().get())) {
            return mModule;
        }
        mModule.reset();
        const auto name = std::string(IModule::descriptor) + "/default";
        ::ndk::SpAIBinder binder(AServiceManager_checkService(name.c_str()));
        if (binder.get() == nullptr) {
            LOG(ERROR) << "AIDL audio HAL (" << name << ") not available";
            return nullptr;
        }
        mModule = IModule::fromBinder(binder);
        return mModule;
    }

    std::shared_ptr<IHalAdapterVendorExtension> vendorExtension() {
        if (mVendorExt != nullptr && AIBinder_isAlive(mVendorExt->asBinder().get())) {
            return mVendorExt;
        }
        mVendorExt.reset();
        const auto name = std::string(IHalAdapterVendorExtension::descriptor) + "/default";
        ::ndk::SpAIBinder binder(AServiceManager_checkService(name.c_str()));
        if (binder.get() == nullptr) {
            if (!mLoggedMissingVendorExt) {
                LOG(WARNING) << "AIDL audio HAL present, but " << name << " is unavailable";
                mLoggedMissingVendorExt = true;
            }
            return nullptr;
        }
        mLoggedMissingVendorExt = false;
        mVendorExt = IHalAdapterVendorExtension::fromBinder(binder);
        return mVendorExt;
    }

    std::shared_ptr<IModule> mModule;
    std::shared_ptr<IHalAdapterVendorExtension> mVendorExt;
    bool mLoggedMissingVendorExt = false;
};

}  // namespace

AudioCallSlot& AudioCallSlot::get() {
    static AudioCallSlot instance;
    return instance;
}

AudioCallSlot::AudioCallSlot() : mUseQualcommVsid(isQualcommPlatform()) {
    LOG(INFO) << "Audio call slot profile: " << (mUseQualcommVsid ? "Qualcomm (vsid)" : "Exynos");
}

AudioCallSlot::~AudioCallSlot() = default;

AudioCallSlot::Backend* AudioCallSlot::backend() {
    if (mBackend == nullptr) {
        const auto aidlModuleName = std::string(IModule::descriptor) + "/default";
        if (AServiceManager_isDeclared(aidlModuleName.c_str())) {
            LOG(INFO) << "Using AIDL audio HAL backend (" << aidlModuleName << ")";
            mBackend = std::make_unique<AidlAudioBackend>();
        } else {
            LOG(INFO) << "Using HIDL audio@7.0 HAL backend";
            mBackend = std::make_unique<HidlAudioBackend>();
        }
    }
    return mBackend.get();
}

bool AudioCallSlot::set(int slot, uint64_t generation) {
    // Voice session IDs of VOICEMMODE1 and VOICEMMODE2, one per SIM (Qualcomm only).
    static constexpr std::array<const char*, 2> kVsid = {"297816064", "299651072"};
    std::lock_guard lock(mMutex);
    if (generation < mGeneration) {
        return true;
    }
    mGeneration = generation;
    if (slot == -1 && mSlot == -1) {
        return true;
    }
    if (slot >= static_cast<int>(kVsid.size())) {
        LOG(ERROR) << "Invalid audio call slot " << slot;
        return false;
    }

    auto* audio = backend();
    bool ok = true;
    if (mSlot != -1) {
        ok = audio->setParameters({{"g_call_state", "1"}});
        if (mUseQualcommVsid) {
            for (const char* vsid : kVsid) {
                ok = audio->setParameters({{"vsid", vsid}, {"call_state", "1"}}) && ok;
            }
        }
    }
    // The audio HAL keeps the session pending and starts it once it enters IN_CALL.
    if (ok && slot >= 0) {
        ok = audio->setParameters({{"g_call_sim_slot", slot == 0 ? "0x01" : "0x02"}}) &&
             audio->setParameters({{"g_call_state", "2"}});
        if (ok && mUseQualcommVsid) {
            ok = audio->setParameters({{"vsid", kVsid[slot]}, {"call_state", "2"}});
        }
    }
    if (ok) {
        LOG(INFO) << "CS voice session slot " << mSlot << " -> " << slot;
    }
    mSlot = ok ? slot : -2;
    return ok;
}

}  // namespace aidl::android::hardware::radio::samsung
