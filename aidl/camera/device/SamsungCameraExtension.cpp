/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "CamDevSecExt-impl"

#include "SamsungCameraExtension.h"
#include "VendorTags.h"

#include <aidl/android/hardware/camera/device/StreamType.h>
#include <aidl/android/hardware/graphics/common/BufferUsage.h>
#include <cutils/properties.h>
#include <log/log.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace android {
namespace hardware {
namespace camera {
namespace device {
namespace implementation {

using ::aidl::android::hardware::camera::device::StreamType;
using ::aidl::android::hardware::graphics::common::BufferUsage;

namespace {

constexpr const char* kPersistPropPrefix = "persist.vendor.camera.samsung.";
constexpr const char* kRoPropPrefix = "ro.vendor.camera.samsung.";

bool parseBoolString(const char* val, bool fallback) {
    if (strcmp(val, "1") == 0 || strcmp(val, "true") == 0 || strcmp(val, "y") == 0 ||
        strcmp(val, "yes") == 0 || strcmp(val, "on") == 0) {
        return true;
    }
    if (strcmp(val, "0") == 0 || strcmp(val, "false") == 0 || strcmp(val, "n") == 0 ||
        strcmp(val, "no") == 0 || strcmp(val, "off") == 0) {
        return false;
    }
    return fallback;
}

bool resolveLiveHdrMode(const camera_metadata_t* settings, bool hasVideoStream,
                        int32_t photoDefaultMode, bool videoDefaultEnable, int32_t* outMode) {
    if (settings != nullptr) {
        camera_metadata_ro_entry_t entry;
        // Disable Live HDR when manual exposure (AE_MODE_OFF) is requested so multi-frame
        // HDR bracketing does not interfere with explicit manual shutter/ISO controls.
        if (find_camera_metadata_ro_entry(settings, ANDROID_CONTROL_AE_MODE, &entry) == 0 &&
            entry.count > 0 && entry.data.u8[0] == ANDROID_CONTROL_AE_MODE_OFF) {
            *outMode = 0;  // OFF
            return true;
        }

        // Map explicit AOSP HDR scene mode to Samsung Live HDR ON.
        if (find_camera_metadata_ro_entry(settings, ANDROID_CONTROL_MODE, &entry) == 0 &&
            entry.count > 0 && entry.data.u8[0] == ANDROID_CONTROL_MODE_USE_SCENE_MODE) {
            camera_metadata_ro_entry_t sceneEntry;
            if (find_camera_metadata_ro_entry(settings, ANDROID_CONTROL_SCENE_MODE, &sceneEntry) ==
                        0 &&
                sceneEntry.count > 0 && sceneEntry.data.u8[0] == ANDROID_CONTROL_SCENE_MODE_HDR) {
                *outMode = 1;  // ON
                return true;
            }
        }
    }

    if (!hasVideoStream && photoDefaultMode > 0) {
        *outMode = photoDefaultMode;
        return true;
    }
    if (hasVideoStream && videoDefaultEnable) {
        *outMode = 4;  // AUTO_3P_VIDEO
        return true;
    }
    return false;
}

void mergeSessionKeys(const SamsungVendorTags& tags,
                      ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    camera_metadata_entry_t aospSessionKeys =
            metadata->find(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS);
    std::vector<int32_t> mergedKeys;
    if (aospSessionKeys.count > 0 && aospSessionKeys.type == TYPE_INT32) {
        mergedKeys.assign(aospSessionKeys.data.i32,
                          aospSessionKeys.data.i32 + aospSessionKeys.count);
    }

    bool updated = false;
    auto addSessionKey = [&](int32_t key) {
        if (std::find(mergedKeys.begin(), mergedKeys.end(), key) == mergedKeys.end()) {
            mergedKeys.push_back(key);
            updated = true;
        }
    };

    if (tags.requestAvailableSessionKeys != 0) {
        camera_metadata_entry_t secSessionKeys = metadata->find(tags.requestAvailableSessionKeys);
        if (secSessionKeys.count > 0 && secSessionKeys.type == TYPE_INT32) {
            for (size_t i = 0; i < secSessionKeys.count; i++) {
                addSessionKey(secSessionKeys.data.i32[i]);
            }
        }
    }

    if (tags.controlCameraClient != 0) {
        addSessionKey(static_cast<int32_t>(tags.controlCameraClient));
    }

    if (updated) {
        metadata->update(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, mergedKeys.data(),
                         mergedKeys.size());
    }
}

void advertiseVdis(const SamsungVendorTags& tags,
                   ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.unihalVideoVdisMode == 0) {
        return;
    }
    camera_metadata_entry_t vstabEntry =
            metadata->find(ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES);
    std::vector<uint8_t> modes;
    if (vstabEntry.count > 0) {
        modes.assign(vstabEntry.data.u8, vstabEntry.data.u8 + vstabEntry.count);
    } else {
        modes.push_back(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF);
    }
    if (std::find(modes.begin(), modes.end(), ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_ON) ==
        modes.end()) {
        modes.push_back(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_ON);
        metadata->update(ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES, modes.data(),
                         modes.size());
    }
}

void advertiseSceneModeHdr(const SamsungVendorTags& tags,
                           ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.controlLiveHdrAvailableModes == 0) {
        return;
    }
    camera_metadata_entry_t secLiveHdr = metadata->find(tags.controlLiveHdrAvailableModes);
    if (secLiveHdr.count == 0 || secLiveHdr.type != TYPE_INT32) {
        return;
    }
    bool supportsHdr = false;
    for (size_t i = 0; i < secLiveHdr.count; i++) {
        if (secLiveHdr.data.i32[i] == 1 || secLiveHdr.data.i32[i] == 2) {
            supportsHdr = true;
            break;
        }
    }
    if (!supportsHdr) {
        return;
    }
    camera_metadata_entry_t sceneModes = metadata->find(ANDROID_CONTROL_AVAILABLE_SCENE_MODES);
    if (sceneModes.count == 0 || sceneModes.type != TYPE_BYTE) {
        return;
    }
    std::vector<uint8_t> modes(sceneModes.data.u8, sceneModes.data.u8 + sceneModes.count);
    if (std::find(modes.begin(), modes.end(), ANDROID_CONTROL_SCENE_MODE_HDR) == modes.end()) {
        modes.push_back(ANDROID_CONTROL_SCENE_MODE_HDR);
        metadata->update(ANDROID_CONTROL_AVAILABLE_SCENE_MODES, modes.data(), modes.size());
    }
}

void extendExposureRange(const SamsungVendorTags& tags,
                         ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.sensorInfoExposureTimeRange == 0) {
        return;
    }
    camera_metadata_entry_t secExp = metadata->find(tags.sensorInfoExposureTimeRange);
    camera_metadata_entry_t aospExp = metadata->find(ANDROID_SENSOR_INFO_EXPOSURE_TIME_RANGE);
    if (secExp.count != 2 || secExp.type != TYPE_INT64 || aospExp.count != 2 ||
        aospExp.type != TYPE_INT64) {
        return;
    }
    int64_t newMin = aospExp.data.i64[0];
    int64_t newMax = aospExp.data.i64[1];
    if (secExp.data.i64[0] > 0 && secExp.data.i64[0] < newMin) {
        newMin = secExp.data.i64[0];
    }
    if (secExp.data.i64[1] > newMax) {
        newMax = secExp.data.i64[1];
    }
    if (newMin != aospExp.data.i64[0] || newMax != aospExp.data.i64[1]) {
        int64_t range[2] = {newMin, newMax};
        metadata->update(ANDROID_SENSOR_INFO_EXPOSURE_TIME_RANGE, range, 2);

        // Preserve Camera2 invariant: maxFrameDuration >= maxExposureTime.
        camera_metadata_entry_t maxDur = metadata->find(ANDROID_SENSOR_INFO_MAX_FRAME_DURATION);
        if (maxDur.count == 1 && maxDur.type == TYPE_INT64 && maxDur.data.i64[0] < newMax) {
            metadata->update(ANDROID_SENSOR_INFO_MAX_FRAME_DURATION, &newMax, 1);
        }
    }
}

void extendSensitivityRange(const SamsungVendorTags& tags,
                            ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.sensorInfoSensitivityRange == 0) {
        return;
    }
    camera_metadata_entry_t secSens = metadata->find(tags.sensorInfoSensitivityRange);
    camera_metadata_entry_t aospSens = metadata->find(ANDROID_SENSOR_INFO_SENSITIVITY_RANGE);
    if (secSens.count != 2 || secSens.type != TYPE_INT32 || aospSens.count != 2 ||
        aospSens.type != TYPE_INT32) {
        return;
    }
    int32_t newMin = aospSens.data.i32[0];
    int32_t newMax = aospSens.data.i32[1];
    if (secSens.data.i32[0] > 0 && secSens.data.i32[0] < newMin) {
        newMin = secSens.data.i32[0];
    }
    if (secSens.data.i32[1] > newMax) {
        newMax = secSens.data.i32[1];
    }
    if (newMin != aospSens.data.i32[0] || newMax != aospSens.data.i32[1]) {
        int32_t range[2] = {newMin, newMax};
        metadata->update(ANDROID_SENSOR_INFO_SENSITIVITY_RANGE, range, 2);
    }
}

void extendZoomRange(const SamsungVendorTags& tags,
                     ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    float secMinZoom = 0.0f;
    float secMaxZoom = 0.0f;

    if (tags.scalerAvailableMinDigitalZoom != 0) {
        camera_metadata_entry_t entry = metadata->find(tags.scalerAvailableMinDigitalZoom);
        if (entry.count > 0 && entry.type == TYPE_FLOAT && entry.data.f[0] > 0.0f) {
            secMinZoom = entry.data.f[0];
        }
    }
    if (tags.scalerAvailableMaxDigitalZoom != 0) {
        camera_metadata_entry_t entry = metadata->find(tags.scalerAvailableMaxDigitalZoom);
        if (entry.count > 0 && entry.type == TYPE_FLOAT && entry.data.f[0] >= 1.0f) {
            secMaxZoom = entry.data.f[0];
        }
    }

    if (secMaxZoom >= 1.0f) {
        camera_metadata_entry_t aospMaxZoom =
                metadata->find(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM);
        if (aospMaxZoom.count == 1 && aospMaxZoom.type == TYPE_FLOAT &&
            secMaxZoom > aospMaxZoom.data.f[0]) {
            metadata->update(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &secMaxZoom, 1);
        }
    }

    camera_metadata_entry_t aospZoomRange = metadata->find(ANDROID_CONTROL_ZOOM_RATIO_RANGE);
    if (aospZoomRange.count == 2 && aospZoomRange.type == TYPE_FLOAT) {
        float newMin = aospZoomRange.data.f[0];
        float newMax = aospZoomRange.data.f[1];
        if (secMinZoom > 0.0f && secMinZoom < newMin) {
            newMin = secMinZoom;
        }
        if (secMaxZoom > newMax) {
            newMax = secMaxZoom;
        }
        if (newMin != aospZoomRange.data.f[0] || newMax != aospZoomRange.data.f[1]) {
            float range[2] = {newMin, newMax};
            metadata->update(ANDROID_CONTROL_ZOOM_RATIO_RANGE, range, 2);
        }
    }
}

void extendThumbnailSizes(const SamsungVendorTags& tags,
                          ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.jpegAvailableThumbnailSizes == 0) {
        return;
    }
    camera_metadata_entry_t secThumbs = metadata->find(tags.jpegAvailableThumbnailSizes);
    camera_metadata_entry_t aospThumbs = metadata->find(ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES);
    if (secThumbs.count < 2 || (secThumbs.count % 2) != 0 || secThumbs.type != TYPE_INT32 ||
        aospThumbs.count < 2 || (aospThumbs.count % 2) != 0 || aospThumbs.type != TYPE_INT32) {
        return;
    }

    std::vector<std::pair<int32_t, int32_t>> sizes;
    sizes.reserve((aospThumbs.count + secThumbs.count) / 2);
    for (size_t i = 0; i < aospThumbs.count; i += 2) {
        sizes.emplace_back(aospThumbs.data.i32[i], aospThumbs.data.i32[i + 1]);
    }

    bool added = false;
    for (size_t i = 0; i < secThumbs.count; i += 2) {
        const int32_t w = secThumbs.data.i32[i];
        const int32_t h = secThumbs.data.i32[i + 1];
        if (w <= 0 || h <= 0) {
            continue;
        }
        std::pair<int32_t, int32_t> dim(w, h);
        if (std::find(sizes.begin(), sizes.end(), dim) == sizes.end()) {
            sizes.push_back(dim);
            added = true;
        }
    }

    if (added) {
        std::sort(sizes.begin(), sizes.end(),
                  [](const std::pair<int32_t, int32_t>& a, const std::pair<int32_t, int32_t>& b) {
                      const int64_t areaA = static_cast<int64_t>(a.first) * a.second;
                      const int64_t areaB = static_cast<int64_t>(b.first) * b.second;
                      if (areaA != areaB) return areaA < areaB;
                      if (a.first != b.first) return a.first < b.first;
                      return a.second < b.second;
                  });
        std::vector<int32_t> flat;
        flat.reserve(sizes.size() * 2);
        for (const auto& dim : sizes) {
            flat.push_back(dim.first);
            flat.push_back(dim.second);
        }
        metadata->update(ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES, flat.data(), flat.size());
    }
}

void extendEffects(const SamsungVendorTags& tags,
                   ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (tags.controlAvailableEffects == 0) {
        return;
    }
    camera_metadata_entry_t secEffects = metadata->find(tags.controlAvailableEffects);
    camera_metadata_entry_t aospEffects = metadata->find(ANDROID_CONTROL_AVAILABLE_EFFECTS);
    if (secEffects.count == 0 || secEffects.type != TYPE_BYTE || aospEffects.count == 0 ||
        aospEffects.type != TYPE_BYTE) {
        return;
    }
    std::vector<uint8_t> effects(aospEffects.data.u8, aospEffects.data.u8 + aospEffects.count);
    bool added = false;
    for (size_t i = 0; i < secEffects.count; i++) {
        const uint8_t eff = secEffects.data.u8[i];
        if (eff <= ANDROID_CONTROL_EFFECT_MODE_AQUA &&
            std::find(effects.begin(), effects.end(), eff) == effects.end()) {
            effects.push_back(eff);
            added = true;
        }
    }
    if (added) {
        metadata->update(ANDROID_CONTROL_AVAILABLE_EFFECTS, effects.data(), effects.size());
    }
}

}  // namespace

bool SamsungCameraExtension::getExtensionBool(const char* name, bool defaultVal) {
    char buf[PROPERTY_VALUE_MAX] = {};
    std::string persistKey = std::string(kPersistPropPrefix) + name;
    if (property_get(persistKey.c_str(), buf, "") > 0) {
        return parseBoolString(buf, defaultVal);
    }
    std::string roKey = std::string(kRoPropPrefix) + name;
    return property_get_bool(roKey.c_str(), defaultVal);
}

int32_t SamsungCameraExtension::getExtensionInt32(const char* name, int32_t defaultVal) {
    char buf[PROPERTY_VALUE_MAX] = {};
    std::string persistKey = std::string(kPersistPropPrefix) + name;
    if (property_get(persistKey.c_str(), buf, "") > 0) {
        char* end = nullptr;
        errno = 0;
        long parsed = strtol(buf, &end, 0);
        if (errno == 0 && end != buf && *end == '\0') {
            return static_cast<int32_t>(parsed);
        }
    }
    std::string roKey = std::string(kRoPropPrefix) + name;
    return property_get_int32(roKey.c_str(), defaultVal);
}

std::string SamsungCameraExtension::getExtensionString(const char* name, const char* defaultVal) {
    char buf[PROPERTY_VALUE_MAX] = {};
    std::string persistKey = std::string(kPersistPropPrefix) + name;
    if (property_get(persistKey.c_str(), buf, "") > 0) {
        return std::string(buf);
    }
    std::string roKey = std::string(kRoPropPrefix) + name;
    property_get(roKey.c_str(), buf, defaultVal != nullptr ? defaultVal : "");
    return std::string(buf);
}

void SamsungCameraExtension::augmentCameraCharacteristics(
        const std::string& /*cameraId*/,
        ::android::hardware::camera::common::helper::CameraMetadata* metadata) {
    if (metadata == nullptr) {
        return;
    }

    const SamsungVendorTags& tags = getSamsungVendorTags();

    // Always merge Samsung vendor session keys when present so CameraService does not
    // strip vendor session parameters (e.g. cameraClient for CameraX Extensions).
    mergeSessionKeys(tags, metadata);

    if (getExtensionBool("vdis_bridge", false)) {
        advertiseVdis(tags, metadata);
    }
    if (getExtensionInt32("live_hdr_mode", kSecLiveHdrModeOff) > 0) {
        advertiseSceneModeHdr(tags, metadata);
    }
    if (getExtensionBool("extend_exposure_range", false)) {
        extendExposureRange(tags, metadata);
    }
    if (getExtensionBool("extend_sensitivity_range", false)) {
        extendSensitivityRange(tags, metadata);
    }
    if (getExtensionBool("extend_zoom", false)) {
        extendZoomRange(tags, metadata);
    }
    if (getExtensionBool("extend_thumbnail_sizes", false)) {
        extendThumbnailSizes(tags, metadata);
    }
    if (getExtensionBool("extend_effects", false)) {
        extendEffects(tags, metadata);
    }
}

void SamsungCameraExtension::loadSessionConfig() {
    mConfig.unihalPkg = getExtensionString("unihal_pkg", "");
    mConfig.vdisBridge = getExtensionBool("vdis_bridge", false);
    mConfig.liveHdrPhotoMode = getExtensionInt32("live_hdr_mode", kSecLiveHdrModeOff);
    mConfig.liveHdrVideo = getExtensionBool("live_hdr_video", false);
    mConfig.zoomBridge = getExtensionBool("zoom_bridge", false);
}

void SamsungCameraExtension::initialize(const std::string& cameraId, camera3_device_t* device) {
    mCameraId = cameraId;
    mDevice = device;
    mHasVideoStream = false;
    mIsSamsungClientSession = false;

    (void)getSamsungVendorTags();
    loadSessionConfig();
    applyUniHalParameters();
}

int SamsungCameraExtension::setDeviceParameters(const std::string& params) const {
#ifdef CAMERA_HAS_SET_PARAMETERS
    if (mDevice == nullptr || mDevice->ops == nullptr || mDevice->ops->set_parameters == nullptr) {
        return -ENOSYS;
    }
    int rc = mDevice->ops->set_parameters(mDevice, params.c_str());
    ALOGI("%s[cam %s]: set_parameters(\"%s\") -> %d", __FUNCTION__, mCameraId.c_str(),
          params.c_str(), rc);
    return rc;
#else
    (void)params;
    return -ENOSYS;
#endif
}

void SamsungCameraExtension::applyUniHalParameters() const {
    if (mConfig.unihalPkg.empty() || mConfig.unihalPkg == "none") {
        return;
    }
    setDeviceParameters("pkgName=" + mConfig.unihalPkg + ";");
}

bool SamsungCameraExtension::isSamsungClientRequest(
        const camera_metadata_t* requestSettings) const {
    if (mIsSamsungClientSession) {
        return true;
    }
    const SamsungVendorTags& tags = getSamsungVendorTags();
    if (requestSettings == nullptr || tags.controlCameraClient == 0) {
        return false;
    }
    camera_metadata_ro_entry_t roEntry;
    return find_camera_metadata_ro_entry(requestSettings, tags.controlCameraClient, &roEntry) == 0;
}

bool SamsungCameraExtension::applySessionParameters(
        const StreamConfiguration& requestedConfiguration, const camera_metadata_t* sessionParams,
        ::android::hardware::camera::common::helper::CameraMetadata* outParams) {
    mHasVideoStream = false;
    for (const auto& stream : requestedConfiguration.streams) {
        if (stream.streamType == StreamType::OUTPUT &&
            ((static_cast<int64_t>(stream.usage) &
              static_cast<int64_t>(BufferUsage::VIDEO_ENCODER)) != 0)) {
            mHasVideoStream = true;
            break;
        }
    }

    if (outParams == nullptr) {
        return false;
    }

    // Refresh cached config on stream reconfiguration so runtime debug overrides apply cleanly.
    loadSessionConfig();

    outParams->clear();
    if (sessionParams != nullptr) {
        outParams->append(sessionParams);
    }

    const SamsungVendorTags& tags = getSamsungVendorTags();

    // Never override sessions explicitly driven by CameraX Extensions or Samsung SDK clients.
    mIsSamsungClientSession =
            (tags.controlCameraClient != 0 && outParams->exists(tags.controlCameraClient));
    if (mIsSamsungClientSession) {
        return false;
    }

    bool modified = false;

    // 1. Bridge AOSP video stabilization -> UniHAL VDIS session parameters.
    if (mConfig.vdisBridge && mHasVideoStream) {
        camera_metadata_entry_t vstab = outParams->find(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE);
        const bool vstabOn =
                (vstab.count > 0 &&
                 (vstab.data.u8[0] == ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_ON ||
                  vstab.data.u8[0] ==
                          ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_PREVIEW_STABILIZATION));
        if (vstabOn) {
            if (tags.unihalVideoMode != 0 && !outParams->exists(tags.unihalVideoMode)) {
                int32_t videoMode = kSecUnihalVideoModeVdis;
                outParams->update(tags.unihalVideoMode, &videoMode, 1);
                modified = true;
            }
            if (tags.unihalVideoVdisMode != 0 && !outParams->exists(tags.unihalVideoVdisMode)) {
                int32_t vdisMode = kSecUnihalVideoVdisModeOn;
                outParams->update(tags.unihalVideoVdisMode, &vdisMode, 1);
                modified = true;
            }
            if (tags.controlShootingMode != 0 && !outParams->exists(tags.controlShootingMode)) {
                int32_t shootingMode = kSecShootingModeVideo;
                outParams->update(tags.controlShootingMode, &shootingMode, 1);
                modified = true;
            }
        }
    }

    // 2. Bridge AOSP HDR scene mode / AE_MODE_OFF / default Live HDR -> liveHdrMode.
    const bool liveHdrBridge = (mConfig.liveHdrPhotoMode > 0 || mConfig.liveHdrVideo);
    if (liveHdrBridge && tags.controlLiveHdrMode != 0 &&
        !outParams->exists(tags.controlLiveHdrMode)) {
        int32_t hdrMode = kSecLiveHdrModeOff;
        if (resolveLiveHdrMode(sessionParams, mHasVideoStream, mConfig.liveHdrPhotoMode,
                               mConfig.liveHdrVideo, &hdrMode)) {
            outParams->update(tags.controlLiveHdrMode, &hdrMode, 1);
            modified = true;
        }
    }

    // 3. Bridge AOSP zoomRatio -> samsung.android.scaler.zoomRatio.
    if (mConfig.zoomBridge && tags.scalerZoomRatio != 0 &&
        !outParams->exists(tags.scalerZoomRatio)) {
        camera_metadata_entry_t zoomEntry = outParams->find(ANDROID_CONTROL_ZOOM_RATIO);
        if (zoomEntry.count > 0 && zoomEntry.type == TYPE_FLOAT && zoomEntry.data.f[0] > 0.0f) {
            float zoomRatio = zoomEntry.data.f[0];
            outParams->update(tags.scalerZoomRatio, &zoomRatio, 1);
            modified = true;
        }
    }

    return modified;
}

bool SamsungCameraExtension::applyCaptureRequestSettings(
        const camera_metadata_t* requestSettings,
        ::android::hardware::camera::common::helper::CameraMetadata* outSettings,
        bool alreadyCopied) const {
    if (requestSettings == nullptr || outSettings == nullptr) {
        return false;
    }

    const SamsungVendorTags& tags = getSamsungVendorTags();
    const bool isSecClient = isSamsungClientRequest(requestSettings);
    camera_metadata_ro_entry_t roEntry;

    bool needVdis = false;
    if (!isSecClient && mConfig.vdisBridge && mHasVideoStream &&
        find_camera_metadata_ro_entry(requestSettings, ANDROID_CONTROL_VIDEO_STABILIZATION_MODE,
                                      &roEntry) == 0 &&
        roEntry.count > 0) {
        const uint8_t mode = roEntry.data.u8[0];
        if (mode == ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_ON ||
            mode == ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_PREVIEW_STABILIZATION) {
            needVdis = true;
        }
    }

    int32_t hdrMode = kSecLiveHdrModeOff;
    const bool liveHdrBridge = (mConfig.liveHdrPhotoMode > 0 || mConfig.liveHdrVideo);
    const bool needLiveHdr =
            (!isSecClient && liveHdrBridge && tags.controlLiveHdrMode != 0 &&
             find_camera_metadata_ro_entry(requestSettings, tags.controlLiveHdrMode, &roEntry) !=
                     0 &&
             resolveLiveHdrMode(requestSettings, mHasVideoStream, mConfig.liveHdrPhotoMode,
                                mConfig.liveHdrVideo, &hdrMode));

    float zoomRatio = 0.0f;
    bool needZoom = false;
    if (mConfig.zoomBridge && tags.scalerZoomRatio != 0 &&
        find_camera_metadata_ro_entry(requestSettings, tags.scalerZoomRatio, &roEntry) != 0 &&
        find_camera_metadata_ro_entry(requestSettings, ANDROID_CONTROL_ZOOM_RATIO, &roEntry) == 0 &&
        roEntry.count > 0 && roEntry.type == TYPE_FLOAT && roEntry.data.f[0] > 0.0f) {
        zoomRatio = roEntry.data.f[0];
        needZoom = true;
    }

    if (!needVdis && !needLiveHdr && !needZoom) {
        return false;
    }

    if (!alreadyCopied) {
        outSettings->clear();
        outSettings->append(requestSettings);
    }

    bool modified = false;
    if (needVdis) {
        if (tags.unihalVideoMode != 0 && !outSettings->exists(tags.unihalVideoMode)) {
            int32_t videoMode = kSecUnihalVideoModeVdis;
            outSettings->update(tags.unihalVideoMode, &videoMode, 1);
            modified = true;
        }
        if (tags.unihalVideoVdisMode != 0 && !outSettings->exists(tags.unihalVideoVdisMode)) {
            int32_t vdisMode = kSecUnihalVideoVdisModeOn;
            outSettings->update(tags.unihalVideoVdisMode, &vdisMode, 1);
            modified = true;
        }
        if (tags.controlShootingMode != 0 && !outSettings->exists(tags.controlShootingMode)) {
            int32_t shootingMode = kSecShootingModeVideo;
            outSettings->update(tags.controlShootingMode, &shootingMode, 1);
            modified = true;
        }
    }

    if (needLiveHdr && !outSettings->exists(tags.controlLiveHdrMode)) {
        outSettings->update(tags.controlLiveHdrMode, &hdrMode, 1);
        modified = true;
    }

    if (needZoom && !outSettings->exists(tags.scalerZoomRatio)) {
        outSettings->update(tags.scalerZoomRatio, &zoomRatio, 1);
        modified = true;
    }

    return modified;
}

bool SamsungCameraExtension::augmentCaptureResult(
        const camera_metadata_t* halResult,
        ::android::hardware::camera::common::helper::CameraMetadata* outResult,
        bool alreadyCopied) const {
    if (halResult == nullptr || outResult == nullptr || !mConfig.zoomBridge) {
        return false;
    }

    const SamsungVendorTags& tags = getSamsungVendorTags();
    if (tags.scalerZoomRatio == 0) {
        return false;
    }

    camera_metadata_ro_entry_t aospZoom;
    if (find_camera_metadata_ro_entry(halResult, ANDROID_CONTROL_ZOOM_RATIO, &aospZoom) == 0) {
        return false;
    }

    camera_metadata_ro_entry_t secZoom;
    if (find_camera_metadata_ro_entry(halResult, tags.scalerZoomRatio, &secZoom) != 0 ||
        secZoom.count == 0 || secZoom.type != TYPE_FLOAT || secZoom.data.f[0] <= 0.0f) {
        return false;
    }

    if (!alreadyCopied) {
        outResult->clear();
        outResult->append(halResult);
    }

    float zoomRatio = secZoom.data.f[0];
    outResult->update(ANDROID_CONTROL_ZOOM_RATIO, &zoomRatio, 1);
    return true;
}

}  // namespace implementation
}  // namespace device
}  // namespace camera
}  // namespace hardware
}  // namespace android
