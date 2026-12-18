/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SoundBoosterWrapper"

#include <algorithm>
#include <atomic>
#include <dlfcn.h>
#include <errno.h>
#include <mutex>
#include <new>
#include <stdint.h>
#include <string.h>
#include <vector>

#include <hardware/audio.h>
#include <hardware/audio_effect.h>
#include <log/log.h>

namespace android {

namespace {

#if defined(__LP64__)
constexpr const char* kVendorSbPath = "/vendor/lib64/soundfx/libsamsungSoundbooster_plus.so";
#else
constexpr const char* kVendorSbPath = "/vendor/lib/soundfx/libsamsungSoundbooster_plus.so";
#endif
constexpr const char* kVendorSbSoname = "libsamsungSoundbooster_plus.so";

// Custom wrapper parameter: injects real speaker linear volume (Q8.24, 0..1<<24)
// so SoundBooster's 16-step volume-dependent multi-band DRC tracks actual
// speaker volume instead of AOSP's session-0 unity (0 dB) volume.
constexpr int32_t kSbParamVolumeLinear = 0x100;
constexpr uint32_t kUnityVolumeQ24 = 1u << 24;

std::mutex gLibMutex;
void* gVendorDlHandle = nullptr;
audio_effect_library_t* gVendorLib = nullptr;

audio_effect_library_t* GetVendorLibrary() {
    std::lock_guard<std::mutex> lock(gLibMutex);
    if (gVendorLib != nullptr) {
        return gVendorLib;
    }

    void* handle = dlopen(kVendorSbPath, RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        handle = dlopen(kVendorSbSoname, RTLD_NOW | RTLD_LOCAL);
    }
    if (handle == nullptr) {
        ALOGE("Failed to dlopen %s: %s", kVendorSbPath, dlerror());
        return nullptr;
    }

    auto* lib = reinterpret_cast<audio_effect_library_t*>(
            dlsym(handle, AUDIO_EFFECT_LIBRARY_INFO_SYM_AS_STR));
    if (lib == nullptr || lib->tag != AUDIO_EFFECT_LIBRARY_TAG || lib->create_effect == nullptr ||
        lib->release_effect == nullptr || lib->get_descriptor == nullptr) {
        ALOGE("Invalid %s symbol in %s", AUDIO_EFFECT_LIBRARY_INFO_SYM_AS_STR, kVendorSbPath);
        dlclose(handle);
        return nullptr;
    }

    gVendorDlHandle = handle;
    gVendorLib = lib;
    ALOGI("Loaded vendor SoundBooster library (%s)", lib->name ? lib->name : "unknown");
    return gVendorLib;
}

struct WrapperContext {
    const struct effect_interface_s* itfe;
    effect_handle_t inner;
    audio_effect_library_t* innerLib;

    std::mutex cmdLock;
    std::atomic<bool> enabled{false};
    std::atomic<bool> offloaded{false};
    std::atomic<bool> isSpeaker{true};
    std::atomic<uint8_t> outputAccessMode{EFFECT_BUFFER_ACCESS_WRITE};
    std::atomic<audio_format_t> outputFormat{AUDIO_FORMAT_INVALID};
    std::atomic<uint32_t> outputChannels{0};
    std::atomic<size_t> frameSizeBytes{0};

    uint32_t injectedVol[2] = {kUnityVolumeQ24, kUnityVolumeQ24};
    bool hasInjectedVol = false;

    std::vector<uint8_t> scratch;
};

void CopyOrAccumulate(const WrapperContext* ctx, const audio_buffer_t* src,
                      audio_buffer_t* dst) {
    if (src == nullptr || dst == nullptr || src->raw == nullptr || dst->raw == nullptr ||
        src->raw == dst->raw) {
        return;
    }
    const uint8_t accessMode = ctx->outputAccessMode.load(std::memory_order_acquire);
    const audio_format_t format = ctx->outputFormat.load(std::memory_order_acquire);
    const uint32_t channels = ctx->outputChannels.load(std::memory_order_acquire);
    const size_t frameSize = ctx->frameSizeBytes.load(std::memory_order_acquire);

    if (accessMode == EFFECT_BUFFER_ACCESS_ACCUMULATE) {
        const size_t samples = src->frameCount * channels;
        if (format == AUDIO_FORMAT_PCM_FLOAT) {
            for (size_t i = 0; i < samples; ++i) {
                dst->f32[i] += src->f32[i];
            }
            return;
        }
        if (format == AUDIO_FORMAT_PCM_16_BIT) {
            for (size_t i = 0; i < samples; ++i) {
                const int32_t sum =
                        static_cast<int32_t>(dst->s16[i]) + static_cast<int32_t>(src->s16[i]);
                dst->s16[i] = static_cast<int16_t>(std::clamp(sum, -32768, 32767));
            }
            return;
        }
    }

    if (frameSize > 0) {
        memcpy(dst->raw, src->raw, src->frameCount * frameSize);
    }
}

void PushInjectedVolumeLocked(WrapperContext* ctx) {
    if (!ctx->hasInjectedVol || ctx->inner == nullptr) {
        return;
    }
    uint32_t volCmd[2] = {ctx->injectedVol[0], ctx->injectedVol[1]};
    uint32_t reply[2] = {0, 0};
    uint32_t replySize = sizeof(reply);
    (*ctx->inner)
            ->command(ctx->inner, EFFECT_CMD_SET_VOLUME, sizeof(volCmd), volCmd, &replySize, reply);
}

int Wrapper_process(effect_handle_t self, audio_buffer_t* inBuffer, audio_buffer_t* outBuffer) {
    auto* ctx = reinterpret_cast<WrapperContext*>(self);
    if (ctx == nullptr || ctx->inner == nullptr) {
        return -EINVAL;
    }
    if (inBuffer == nullptr || outBuffer == nullptr || inBuffer->raw == nullptr ||
        outBuffer->raw == nullptr || inBuffer->frameCount != outBuffer->frameCount) {
        return -EINVAL;
    }

    if (!ctx->enabled.load(std::memory_order_acquire)) {
        CopyOrAccumulate(ctx, inBuffer, outBuffer);
        return -ENODATA;
    }

    if (ctx->offloaded.load(std::memory_order_acquire)) {
        CopyOrAccumulate(ctx, inBuffer, outBuffer);
        return 0;
    }

    // Vendor SB_process returns 0 without copying in->out when device != speaker.
    // Handle non-speaker bypass cleanly here so out-of-place buffers never mute.
    if (!ctx->isSpeaker.load(std::memory_order_acquire)) {
        CopyOrAccumulate(ctx, inBuffer, outBuffer);
        return 0;
    }

    // Fast path: in-place processing (standard AOSP session-0 MixerThread).
    if (inBuffer->raw == outBuffer->raw) {
        return (*ctx->inner)->process(ctx->inner, inBuffer, outBuffer);
    }

    // Safe out-of-place path: vendor SB_process hardcodes frames*4 memcpy and
    // int16 accumulate when in != out, which corrupts PCM_FLOAT stereo audio.
    // Run the vendor engine in-place on a scratch copy, then copy/accumulate out.
    const size_t frameSize = ctx->frameSizeBytes.load(std::memory_order_acquire);
    const size_t bytes = inBuffer->frameCount * frameSize;
    if (bytes == 0) {
        return (*ctx->inner)->process(ctx->inner, inBuffer, outBuffer);
    }

    if (ctx->scratch.size() < bytes) {
        ctx->scratch.resize(bytes);
    }
    memcpy(ctx->scratch.data(), inBuffer->raw, bytes);

    audio_buffer_t tmp{};
    tmp.frameCount = inBuffer->frameCount;
    tmp.raw = ctx->scratch.data();

    const int ret = (*ctx->inner)->process(ctx->inner, &tmp, &tmp);
    if (ret == 0) {
        CopyOrAccumulate(ctx, &tmp, outBuffer);
    }
    return ret;
}

int Wrapper_command(effect_handle_t self, uint32_t cmdCode, uint32_t cmdSize, void* pCmdData,
                    uint32_t* replySize, void* pReplyData) {
    auto* ctx = reinterpret_cast<WrapperContext*>(self);
    if (ctx == nullptr || ctx->inner == nullptr) {
        return -EINVAL;
    }

    std::lock_guard<std::mutex> lock(ctx->cmdLock);

    // Handle offload transition directly: vendor libsamsungSoundbooster_plus.so
    // is a software-only effect and does not implement EFFECT_CMD_OFFLOAD.
    // On offload threads, ADSP MODULE_ID_PP_SB handles speaker SoundBooster.
    if (cmdCode == EFFECT_CMD_OFFLOAD) {
        if (pCmdData == nullptr || cmdSize < sizeof(effect_offload_param_t)) {
            return -EINVAL;
        }
        const auto* offload = reinterpret_cast<const effect_offload_param_t*>(pCmdData);
        ctx->offloaded.store(offload->isOffload, std::memory_order_release);
        ALOGD("EFFECT_CMD_OFFLOAD: isOffload=%d ioHandle=%d", offload->isOffload,
              offload->ioHandle);
        if (replySize != nullptr && pReplyData != nullptr && *replySize >= sizeof(int32_t)) {
            *reinterpret_cast<int32_t*>(pReplyData) = 0;
            *replySize = sizeof(int32_t);
        }
        return 0;
    }

    // Intercept custom real-volume parameter from SoundAlive's SoundBooster controller.
    if (cmdCode == EFFECT_CMD_SET_PARAM && pCmdData != nullptr &&
        cmdSize >= sizeof(effect_param_t) + 2 * sizeof(uint32_t)) {
        const auto* param = reinterpret_cast<const effect_param_t*>(pCmdData);
        if (param->psize >= sizeof(int32_t) && param->vsize >= sizeof(uint32_t)) {
            const uint32_t voffset = ((param->psize - 1) / sizeof(int32_t) + 1) * sizeof(int32_t);
            if (sizeof(effect_param_t) + voffset + sizeof(uint32_t) <= cmdSize) {
                int32_t paramId = 0;
                memcpy(&paramId, param->data, sizeof(paramId));
                if (paramId == kSbParamVolumeLinear) {
                    uint32_t volQ24 = kUnityVolumeQ24;
                    memcpy(&volQ24, reinterpret_cast<const uint8_t*>(param->data) + voffset,
                           sizeof(volQ24));
                    volQ24 = std::min(volQ24, kUnityVolumeQ24);
                    ctx->injectedVol[0] = volQ24;
                    ctx->injectedVol[1] = volQ24;
                    ctx->hasInjectedVol = true;
                    PushInjectedVolumeLocked(ctx);

                    if (replySize != nullptr && pReplyData != nullptr &&
                        *replySize >= sizeof(int32_t)) {
                        *reinterpret_cast<int32_t*>(pReplyData) = 0;
                        *replySize = sizeof(int32_t);
                    }
                    return 0;
                }
            }
        }
    }

    // Substitute our injected real speaker volume whenever AudioFlinger sends
    // its dummy session-0 unity volume.
    uint32_t substitutedVol[2] = {kUnityVolumeQ24, kUnityVolumeQ24};
    void* forwardedCmdData = pCmdData;
    if (cmdCode == EFFECT_CMD_SET_VOLUME && ctx->hasInjectedVol &&
        cmdSize >= sizeof(substitutedVol)) {
        substitutedVol[0] = ctx->injectedVol[0];
        substitutedVol[1] = ctx->injectedVol[1];
        forwardedCmdData = substitutedVol;
    }

    const int status = (*ctx->inner)
                               ->command(ctx->inner, cmdCode, cmdSize, forwardedCmdData, replySize,
                                         pReplyData);
    if (status != 0) {
        return status;
    }

    switch (cmdCode) {
        case EFFECT_CMD_ENABLE:
            ctx->enabled.store(true, std::memory_order_release);
            PushInjectedVolumeLocked(ctx);
            break;
        case EFFECT_CMD_DISABLE:
            ctx->enabled.store(false, std::memory_order_release);
            break;
        case EFFECT_CMD_SET_DEVICE:
            if (pCmdData != nullptr && cmdSize >= sizeof(uint32_t)) {
                uint32_t device = 0;
                memcpy(&device, pCmdData, sizeof(device));
                ctx->isSpeaker.store(device == AUDIO_DEVICE_OUT_SPEAKER, std::memory_order_release);
            }
            break;
        case EFFECT_CMD_SET_CONFIG:
            if (pCmdData != nullptr && cmdSize >= sizeof(effect_config_t)) {
                const auto* cfg = reinterpret_cast<const effect_config_t*>(pCmdData);
                const uint32_t ch = audio_channel_count_from_out_mask(cfg->outputCfg.channels);
                const audio_format_t fmt = static_cast<audio_format_t>(cfg->outputCfg.format);
                const size_t bps = audio_bytes_per_sample(fmt);
                ctx->outputAccessMode.store(cfg->outputCfg.accessMode, std::memory_order_release);
                ctx->outputFormat.store(fmt, std::memory_order_release);
                ctx->outputChannels.store(ch, std::memory_order_release);
                ctx->frameSizeBytes.store(ch * bps, std::memory_order_release);
                PushInjectedVolumeLocked(ctx);
            }
            break;
        default:
            break;
    }

    return status;
}

int Wrapper_getDescriptor(effect_handle_t self, effect_descriptor_t* pDescriptor) {
    auto* ctx = reinterpret_cast<WrapperContext*>(self);
    if (ctx == nullptr || ctx->inner == nullptr || pDescriptor == nullptr) {
        return -EINVAL;
    }
    const int status = (*ctx->inner)->get_descriptor(ctx->inner, pDescriptor);
    if (status == 0) {
        pDescriptor->flags |= EFFECT_FLAG_OFFLOAD_SUPPORTED;
    }
    return status;
}

const struct effect_interface_s gWrapperInterface = {
        .process = Wrapper_process,
        .command = Wrapper_command,
        .get_descriptor = Wrapper_getDescriptor,
        .process_reverse = nullptr,
};

int SoundBoosterWrapperCreate(const effect_uuid_t* uuid, int32_t sessionId, int32_t ioId,
                              effect_handle_t* pHandle) {
    if (uuid == nullptr || pHandle == nullptr) {
        return -EINVAL;
    }
    audio_effect_library_t* lib = GetVendorLibrary();
    if (lib == nullptr) {
        return -ENOSYS;
    }

    effect_handle_t inner = nullptr;
    const int status = lib->create_effect(uuid, sessionId, ioId, &inner);
    if (status != 0 || inner == nullptr) {
        return status != 0 ? status : -EINVAL;
    }

    auto* ctx = new (std::nothrow) WrapperContext();
    if (ctx == nullptr) {
        lib->release_effect(inner);
        return -ENOMEM;
    }
    ctx->itfe = &gWrapperInterface;
    ctx->inner = inner;
    ctx->innerLib = lib;

    *pHandle = reinterpret_cast<effect_handle_t>(ctx);
    return 0;
}

int SoundBoosterWrapperRelease(effect_handle_t handle) {
    auto* ctx = reinterpret_cast<WrapperContext*>(handle);
    if (ctx == nullptr) {
        return -EINVAL;
    }
    int status = 0;
    if (ctx->inner != nullptr && ctx->innerLib != nullptr) {
        status = ctx->innerLib->release_effect(ctx->inner);
    }
    delete ctx;
    return status;
}

int SoundBoosterWrapperGetDescriptor(const effect_uuid_t* uuid, effect_descriptor_t* pDescriptor) {
    if (uuid == nullptr || pDescriptor == nullptr) {
        return -EINVAL;
    }
    audio_effect_library_t* lib = GetVendorLibrary();
    if (lib == nullptr) {
        return -ENOSYS;
    }
    const int status = lib->get_descriptor(uuid, pDescriptor);
    if (status == 0) {
        pDescriptor->flags |= EFFECT_FLAG_OFFLOAD_SUPPORTED;
    }
    return status;
}

}  // namespace

}  // namespace android

__attribute__((visibility("default"))) audio_effect_library_t AUDIO_EFFECT_LIBRARY_INFO_SYM = {
        .tag = AUDIO_EFFECT_LIBRARY_TAG,
        .version = EFFECT_LIBRARY_API_VERSION,
        .name = "Samsung SoundBooster Wrapper",
        .implementor = "The LineageOS Project",
        .create_effect = android::SoundBoosterWrapperCreate,
        .release_effect = android::SoundBoosterWrapperRelease,
        .get_descriptor = android::SoundBoosterWrapperGetDescriptor,
        .create_effect_3_1 = nullptr,
};
