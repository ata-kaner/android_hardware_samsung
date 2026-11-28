/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <CameraMetadata.h>
#include <aidl/android/hardware/camera/device/StreamConfiguration.h>
#include <hardware/camera3.h>

#include <cstdint>
#include <memory>
#include <string>

namespace android {
namespace hardware {
namespace camera {
namespace device {
namespace implementation {

using ::aidl::android::hardware::camera::device::StreamConfiguration;

/**
 * Extensible Samsung HAL3 / UniHAL bridge for the AIDL camera provider.
 *
 * All optional behaviors default to OFF so devices without UniHAL or with
 * different SoCs are unaffected unless they opt in via
 * ro.vendor.camera.samsung.* (overridable at runtime via
 * persist.vendor.camera.samsung.* for debugging).
 *
 * Device trees that require sensor- or SoC-specific workarounds can subclass
 * SamsungCameraExtension and provide createSamsungCameraExtension() via the
 * samsungCameraVars.target_extension_library Soong variable.
 */
class SamsungCameraExtension {
  public:
    virtual ~SamsungCameraExtension() = default;

    /**
     * Augment static camera characteristics returned by getCameraCharacteristics().
     * Always merges Samsung vendor session keys when present; all other extensions
     * are strictly opt-in.
     */
    virtual void augmentCameraCharacteristics(
            const std::string& cameraId,
            ::android::hardware::camera::common::helper::CameraMetadata* metadata);

    /**
     * Initialize per-session state after camera3->initialize() succeeds.
     * Caches configuration properties and applies optional UniHAL parameters.
     */
    virtual void initialize(const std::string& cameraId, camera3_device_t* device);

    /**
     * Inspect stream configuration and optionally augment session parameters
     * before configure_streams(). On return, outParams always holds a copy of
     * sessionParams (plus any base modifications) when outParams != nullptr.
     */
    virtual bool applySessionParameters(
            const StreamConfiguration& requestedConfiguration,
            const camera_metadata_t* sessionParams,
            ::android::hardware::camera::common::helper::CameraMetadata* outParams);

    /**
     * Optionally augment per-request capture settings before
     * process_capture_request().
     */
    virtual bool applyCaptureRequestSettings(
            const camera_metadata_t* requestSettings,
            ::android::hardware::camera::common::helper::CameraMetadata* outSettings,
            bool alreadyCopied) const;

    /**
     * Optionally augment HAL capture results before returning to the framework.
     */
    virtual bool augmentCaptureResult(
            const camera_metadata_t* halResult,
            ::android::hardware::camera::common::helper::CameraMetadata* outResult,
            bool alreadyCopied) const;

    /**
     * Read opt-in Samsung camera extension properties:
     *   1. persist.vendor.camera.samsung.<name> (runtime debug override)
     *   2. ro.vendor.camera.samsung.<name>      (device vendor.prop default)
     *   3. defaultVal                           (fallback, normally disabled)
     */
    static bool getExtensionBool(const char* name, bool defaultVal = false);
    static int32_t getExtensionInt32(const char* name, int32_t defaultVal = 0);
    static std::string getExtensionString(const char* name, const char* defaultVal = "");

  protected:
    static constexpr int32_t kSecLiveHdrModeOff = 0;
    static constexpr int32_t kSecLiveHdrModeOn = 1;
    static constexpr int32_t kSecLiveHdrModeAuto = 2;
    static constexpr int32_t kSecLiveHdrModeAuto3p = 3;
    static constexpr int32_t kSecLiveHdrModeAuto3pVideo = 4;

    static constexpr int32_t kSecShootingModeVideo = 3;
    static constexpr int32_t kSecUnihalVideoModeVdis = 0x0a;
    static constexpr int32_t kSecUnihalVideoVdisModeOn = 1;

    struct Config {
        std::string unihalPkg;
        bool vdisBridge = false;
        int32_t liveHdrPhotoMode = kSecLiveHdrModeOff;
        bool liveHdrVideo = false;
        bool zoomBridge = false;
    };

    const std::string& cameraId() const { return mCameraId; }
    camera3_device_t* device() const { return mDevice; }
    const Config& config() const { return mConfig; }
    bool hasVideoStream() const { return mHasVideoStream; }
    bool isSamsungClientSession() const { return mIsSamsungClientSession; }
    bool isSamsungClientRequest(const camera_metadata_t* requestSettings) const;

    /**
     * Invoke Samsung HAL3 camera3_device_ops_t::set_parameters when compiled
     * with CAMERA_HAS_SET_PARAMETERS. Returns -ENOSYS if unsupported.
     */
    int setDeviceParameters(const std::string& params) const;

  private:
    void loadSessionConfig();
    void applyUniHalParameters() const;

    std::string mCameraId;
    camera3_device_t* mDevice = nullptr;
    Config mConfig;
    bool mHasVideoStream = false;
    bool mIsSamsungClientSession = false;
};

/**
 * Factory implemented by libcamera_extension_default.samsung or a device-tree
 * override configured via samsungCameraVars.target_extension_library.
 */
std::unique_ptr<SamsungCameraExtension> createSamsungCameraExtension();

}  // namespace implementation
}  // namespace device
}  // namespace camera
}  // namespace hardware
}  // namespace android
