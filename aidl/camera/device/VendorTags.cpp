/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "CamDevSecTags-impl"

#include "VendorTags.h"

#include <VendorTagDescriptor.h>
#include <log/log.h>
#include <utils/String8.h>

#include <mutex>

namespace android {
namespace hardware {
namespace camera {
namespace device {
namespace implementation {

namespace {

uint32_t lookupInDescriptor(const sp<common::helper::VendorTagDescriptor>& vTags,
                            const String8& section, const char* name) {
    uint32_t tag = 0;
    if (vTags->lookupTag(String8(name), section, &tag) == OK) {
        return tag;
    }
    return 0;
}

}  // namespace

uint32_t lookupVendorTag(const char* section, const char* name) {
    if (section == nullptr || name == nullptr) {
        return 0;
    }
    sp<common::helper::VendorTagDescriptor> vTags =
            common::helper::VendorTagDescriptor::getGlobalVendorTagDescriptor();
    if (vTags == nullptr) {
        return 0;
    }
    return lookupInDescriptor(vTags, String8(section), name);
}

const SamsungVendorTags& getSamsungVendorTags() {
    static std::mutex sMutex;
    static bool sInitialized = false;
    static SamsungVendorTags sTags;

    std::lock_guard<std::mutex> lock(sMutex);
    if (sInitialized) {
        return sTags;
    }

    sp<common::helper::VendorTagDescriptor> vTags =
            common::helper::VendorTagDescriptor::getGlobalVendorTagDescriptor();
    if (vTags == nullptr) {
        return sTags;
    }

    const String8 secControl("samsung.android.control");
    const String8 secJpeg("samsung.android.jpeg");
    const String8 secRequest("samsung.android.request");
    const String8 secScaler("samsung.android.scaler");
    const String8 secSensorInfo("samsung.android.sensor.info");
    const String8 secUnihal("samsung.android.unihal");

    sTags.controlAvailableEffects = lookupInDescriptor(vTags, secControl, "availableEffects");
    sTags.controlCameraClient = lookupInDescriptor(vTags, secControl, "cameraClient");
    sTags.controlLiveHdrAvailableModes =
            lookupInDescriptor(vTags, secControl, "liveHdrAvailableModes");
    sTags.controlLiveHdrMode = lookupInDescriptor(vTags, secControl, "liveHdrMode");
    sTags.controlRecordingHint = lookupInDescriptor(vTags, secControl, "recordingHint");
    sTags.controlRecordingMaxFps = lookupInDescriptor(vTags, secControl, "recordingMaxFps");
    sTags.controlShootingMode = lookupInDescriptor(vTags, secControl, "shootingMode");

    sTags.jpegAvailableThumbnailSizes =
            lookupInDescriptor(vTags, secJpeg, "availableThumbnailSizes");

    sTags.requestAvailableSessionKeys =
            lookupInDescriptor(vTags, secRequest, "availableSessionKeys");

    sTags.scalerAvailableMaxDigitalZoom =
            lookupInDescriptor(vTags, secScaler, "availableMaxDigitalZoom");
    sTags.scalerAvailableMinDigitalZoom =
            lookupInDescriptor(vTags, secScaler, "availableMinDigitalZoom");
    sTags.scalerAvailablePreviewStreamConfigurations =
            lookupInDescriptor(vTags, secScaler, "availablePreviewStreamConfigurations");
    sTags.scalerAvailableVideoConfigurations =
            lookupInDescriptor(vTags, secScaler, "availableVideoConfigurations");
    sTags.scalerZoomRatio = lookupInDescriptor(vTags, secScaler, "zoomRatio");

    sTags.sensorInfoExposureTimeRange =
            lookupInDescriptor(vTags, secSensorInfo, "exposureTimeRange");
    sTags.sensorInfoSensitivityRange = lookupInDescriptor(vTags, secSensorInfo, "sensitivityRange");

    sTags.unihalVideoMode = lookupInDescriptor(vTags, secUnihal, "videoMode");
    sTags.unihalVideoVdisMode = lookupInDescriptor(vTags, secUnihal, "videoVdisMode");

    sInitialized = true;
    ALOGD("%s: resolved Samsung tags: cameraClient=0x%x shootingMode=0x%x liveHdrMode=0x%x "
          "recordingHint=0x%x recordingMaxFps=0x%x zoomRatio=0x%x videoMode=0x%x videoVdisMode=0x%x",
          __FUNCTION__, sTags.controlCameraClient, sTags.controlShootingMode,
          sTags.controlLiveHdrMode, sTags.controlRecordingHint, sTags.controlRecordingMaxFps,
          sTags.scalerZoomRatio, sTags.unihalVideoMode, sTags.unihalVideoVdisMode);

    return sTags;
}

}  // namespace implementation
}  // namespace device
}  // namespace camera
}  // namespace hardware
}  // namespace android
