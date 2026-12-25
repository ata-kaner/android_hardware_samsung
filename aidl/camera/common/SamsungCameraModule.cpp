/*
 * Copyright (C) 2024 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "CamComm1.0-SamsungCamModule"
#define ATRACE_TAG ATRACE_TAG_CAMERA

#include <SamsungCameraModule.h>
#include <cutils/trace.h>

namespace android {
namespace hardware {
namespace camera {
namespace common {
namespace helper {

SamsungCameraModule::SamsungCameraModule(camera_module_t* module)
    : CameraModule(module), mModule(module) {}

SamsungCameraModule::~SamsungCameraModule() {}

bool SamsungCameraModule::isSetTorchModeStrengthSupported() {
    return isSetTorchModeSupported() && mModule->set_torch_mode_strength != NULL;
}

int SamsungCameraModule::setTorchModeStrength(const char* camera_id, bool enable, int strength) {
    int res = INVALID_OPERATION;
    if (mModule->set_torch_mode_strength != NULL) {
        ATRACE_BEGIN("camera_module->set_torch_mode_strength");
        res = mModule->set_torch_mode_strength(camera_id, enable, strength);
        ATRACE_END();
    }
    return res;
}

int SamsungCameraModule::getCameraDeviceVersion(int cameraId, uint32_t* version) {
#ifdef CAMERA_NEEDS_SEC_QCOM_RESERVED_FIELD
    if (getModuleApiVersion() >= CAMERA_MODULE_API_VERSION_2_5 &&
        mModule->get_camera_device_version != nullptr) {
        ATRACE_BEGIN("camera_module->get_camera_device_version");
        int res = mModule->get_camera_device_version(cameraId, version);
        ATRACE_END();
        return res;
    }
#else
    (void)cameraId;
    (void)version;
#endif
    return INVALID_OPERATION;
}

int SamsungCameraModule::getDeviceVersion(int cameraId) {
    uint32_t version = 0;
    if (getCameraDeviceVersion(cameraId, &version) == OK) {
        return version;
    }
    return CameraModule::getDeviceVersion(cameraId);
}

int SamsungCameraModule::getConcurrentStreamingCameraIds(
        uint32_t* numCombinations, concurrent_camera_combination_t** combinations) {
#ifdef CAMERA_NEEDS_SEC_QCOM_RESERVED_FIELD
    if (getModuleApiVersion() >= CAMERA_MODULE_API_VERSION_2_5 &&
        mModule->get_concurrent_streaming_camera_ids != nullptr) {
        ATRACE_BEGIN("camera_module->get_concurrent_streaming_camera_ids");
        int res = mModule->get_concurrent_streaming_camera_ids(numCombinations, combinations);
        ATRACE_END();
        return res;
    }
#else
    (void)numCombinations;
    (void)combinations;
#endif
    return INVALID_OPERATION;
}

int SamsungCameraModule::isConcurrentStreamCombinationSupported(
        uint32_t numCombinations, const cameraid_stream_combination_t* combinations) {
#ifdef CAMERA_NEEDS_SEC_QCOM_RESERVED_FIELD
    if (getModuleApiVersion() >= CAMERA_MODULE_API_VERSION_2_5 &&
        mModule->is_concurrent_stream_combination_supported != nullptr) {
        ATRACE_BEGIN("camera_module->is_concurrent_stream_combination_supported");
        int res = mModule->is_concurrent_stream_combination_supported(numCombinations, combinations);
        ATRACE_END();
        return res;
    }
#else
    (void)numCombinations;
    (void)combinations;
#endif
    return INVALID_OPERATION;
}

}  // namespace helper
}  // namespace common
}  // namespace camera
}  // namespace hardware
}  // namespace android
