/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "SamsungCameraExtension.h"

#include <memory>

namespace android {
namespace hardware {
namespace camera {
namespace device {
namespace implementation {

std::unique_ptr<SamsungCameraExtension> createSamsungCameraExtension() {
    return std::make_unique<SamsungCameraExtension>();
}

}  // namespace implementation
}  // namespace device
}  // namespace camera
}  // namespace hardware
}  // namespace android
