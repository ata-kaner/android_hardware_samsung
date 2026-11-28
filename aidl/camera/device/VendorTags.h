/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>

namespace android {
namespace hardware {
namespace camera {
namespace device {
namespace implementation {

/**
 * Cached Samsung vendor tag IDs resolved lazily from the global VendorTagDescriptor.
 * Any tag unsupported by the active camera HAL remains 0.
 */
struct SamsungVendorTags {
    // samsung.android.control
    uint32_t controlAvailableEffects = 0;
    uint32_t controlCameraClient = 0;
    uint32_t controlLiveHdrAvailableModes = 0;
    uint32_t controlLiveHdrMode = 0;
    uint32_t controlRecordingHint = 0;
    uint32_t controlRecordingMaxFps = 0;
    uint32_t controlShootingMode = 0;

    // samsung.android.jpeg
    uint32_t jpegAvailableThumbnailSizes = 0;

    // samsung.android.request
    uint32_t requestAvailableSessionKeys = 0;

    // samsung.android.scaler
    uint32_t scalerAvailableMaxDigitalZoom = 0;
    uint32_t scalerAvailableMinDigitalZoom = 0;
    uint32_t scalerAvailablePreviewStreamConfigurations = 0;
    uint32_t scalerAvailableVideoConfigurations = 0;
    uint32_t scalerZoomRatio = 0;

    // samsung.android.sensor.info
    uint32_t sensorInfoExposureTimeRange = 0;
    uint32_t sensorInfoSensitivityRange = 0;

    // samsung.android.unihal
    uint32_t unihalVideoMode = 0;
    uint32_t unihalVideoVdisMode = 0;
};

/**
 * Resolve a single vendor tag ID from the global VendorTagDescriptor.
 * Returns 0 if the descriptor is unavailable or the tag does not exist.
 */
uint32_t lookupVendorTag(const char* section, const char* name);

/**
 * Return the lazily-initialized set of common Samsung vendor tag IDs.
 */
const SamsungVendorTags& getSamsungVendorTags();

}  // namespace implementation
}  // namespace device
}  // namespace camera
}  // namespace hardware
}  // namespace android
