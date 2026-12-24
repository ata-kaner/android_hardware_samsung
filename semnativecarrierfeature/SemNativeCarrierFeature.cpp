/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "SemNativeCarrierFeature.h"

#include <cutils/properties.h>
#include <json/json.h>
#include <log/log.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <vector>

static_assert(PROPERTY_VALUE_MAX == 92, "PROPERTY_VALUE_MAX mismatch");
#if defined(__LP64__) && defined(_LIBCPP_VERSION)
static_assert(sizeof(SemNativeCarrierFeature) == 0x348, "SemNativeCarrierFeature size mismatch");
#endif

namespace {

constexpr char kLogTag[] = "SemNativeCarrierFeature_vendor";
constexpr char kCarrierFeatureFile[] = "customer_carrier_feature.json";
constexpr char kLastCarrierFeatureFile[] = "last_customer_carrier_feature.json";
constexpr char kOmrCarrierDir[] = "/omr/carrier";
constexpr char kCarrierGroupKey[] = "CarrierFeature_Common_CarrierGroup";
constexpr size_t kMaxUnzipSize = 0x100000;

constexpr uint8_t kRotateTable[256] = {
        1, 1, 0, 2, 2, 4, 5, 0, 4, 7, 1, 6, 5, 3, 3, 1, 2, 5, 0, 6, 2, 2, 4, 2, 2, 3, 0, 2, 1,
        2, 4, 3, 4, 0, 0, 0, 3, 5, 3, 1, 6, 5, 6, 1, 1, 1, 0, 0, 3, 2, 7, 7, 5, 6, 7, 3, 5, 1,
        0, 7, 6, 3, 6, 5, 4, 5, 3, 5, 1, 3, 3, 1, 5, 4, 1, 0, 0, 2, 6, 6, 6, 6, 4, 0, 1, 1, 0,
        5, 5, 4, 2, 4, 6, 1, 7, 1, 2, 1, 1, 6, 5, 4, 7, 6, 5, 1, 6, 7, 0, 2, 6, 3, 1, 7, 1, 1,
        7, 4, 0, 4, 2, 5, 3, 1, 1, 5, 6, 0, 3, 5, 3, 6, 5, 7, 2, 5, 6, 6, 2, 2, 3, 6, 0, 4, 3,
        2, 0, 2, 2, 3, 5, 3, 3, 2, 5, 5, 5, 1, 3, 1, 1, 1, 4, 5, 1, 6, 2, 4, 7, 1, 4, 6, 0, 6,
        4, 3, 2, 6, 1, 6, 3, 2, 1, 6, 7, 3, 2, 1, 1, 5, 6, 7, 2, 2, 2, 7, 4, 6, 7, 5, 3, 1, 4,
        2, 7, 1, 6, 2, 4, 1, 5, 6, 5, 4, 5, 0, 1, 1, 6, 3, 7, 2, 0, 2, 5, 0, 1, 3, 3, 2, 6, 7,
        7, 2, 5, 6, 0, 4, 1, 2, 5, 3, 7, 6, 5, 2, 5, 2, 0, 1, 3, 1, 4, 3, 4, 2,
};

constexpr uint8_t kXorTable[256] = {
        0x41, 0xc5, 0x21, 0xde, 0x6b, 0x1c, 0x95, 0x37, 0x4e, 0x11, 0xaf, 0x06, 0xb0, 0x87, 0xdd,
        0xe9, 0x48, 0x7a, 0xc1, 0xd5, 0x44, 0x77, 0xb2, 0x91, 0xc4, 0x1f, 0x3c, 0x39, 0x5c, 0xa8,
        0x9c, 0xbb, 0x96, 0x5b, 0x45, 0x5d, 0x6e, 0x17, 0x5d, 0x35, 0xd4, 0xcd, 0x40, 0xb0, 0x2e,
        0x02, 0xfc, 0x0c, 0xd3, 0x50, 0xd4, 0xdd, 0x91, 0xe4, 0xbe, 0x8c, 0x27, 0x02, 0xe5, 0xd3,
        0xcc, 0x7d, 0x27, 0x42, 0xa6, 0x3f, 0x97, 0xbd, 0x54, 0xc7, 0xfc, 0xfc, 0x65, 0xa6, 0x51,
        0x0a, 0xdf, 0x01, 0x43, 0xc7, 0xb9, 0x12, 0xb6, 0x66, 0x60, 0xa7, 0x40, 0xef, 0x36, 0xa2,
        0xac, 0xbe, 0x0e, 0x77, 0x79, 0x02, 0xb2, 0xb1, 0x59, 0x3f, 0x5d, 0x6d, 0xb2, 0xcd, 0x42,
        0xdc, 0x20, 0x56, 0x03, 0xc6, 0xf1, 0x5c, 0x3a, 0x02, 0xa7, 0xb0, 0xf3, 0xff, 0x7a, 0xfc,
        0x30, 0x3f, 0xd4, 0x3b, 0x64, 0xd6, 0xd3, 0x3b, 0xf9, 0xef, 0xca, 0x22, 0xca, 0x47, 0xc0,
        0xe6, 0xa9, 0xb0, 0xef, 0xd4, 0xda, 0x90, 0x46, 0x0a, 0x96, 0x5f, 0xe8, 0xfc, 0x8a, 0x2d,
        0xab, 0xf3, 0x55, 0x19, 0x9a, 0x89, 0x0d, 0xdb, 0x74, 0x2e, 0xbb, 0x3b, 0x2a, 0xa6, 0xda,
        0x97, 0x65, 0x89, 0xdc, 0x61, 0xfd, 0xc2, 0xa5, 0x9f, 0x83, 0x11, 0x0e, 0x6a, 0xb8, 0x89,
        0x63, 0x6f, 0x14, 0x12, 0xe5, 0x71, 0x40, 0xe8, 0x4a, 0xc4, 0x9c, 0x1a, 0x38, 0xd4, 0xba,
        0x0c, 0xcd, 0x9c, 0xe0, 0xf5, 0x1a, 0x30, 0x8b, 0x62, 0xa3, 0x33, 0xe7, 0xb1, 0xe1, 0x61,
        0x57, 0x97, 0xc0, 0x07, 0xf3, 0x9b, 0x21, 0x86, 0x05, 0x98, 0x59, 0xd4, 0x8b, 0x3f, 0xb0,
        0xfa, 0xb9, 0x92, 0xe3, 0x97, 0x74, 0x6b, 0xa3, 0x5b, 0xd7, 0xf3, 0x14, 0x8d, 0xb2, 0x2b,
        0x4f, 0x86, 0x06, 0x66, 0xe0, 0x34, 0x8a, 0xcd, 0x48, 0x98, 0x29, 0xda, 0x7c, 0x48, 0x82,
        0xdd,
};

std::mutex gInstanceMutex;
std::mutex gFeatureMutex;

std::string stripNewlines(std::string value) {
    value.erase(std::remove(value.begin(), value.end(), '\n'), value.end());
    return value;
}

bool parseJsonFile(const char* path, bool allowPlaintextFallback, Json::Value* outRoot) {
    if (path == nullptr || outRoot == nullptr) {
        return false;
    }

    Json::CharReaderBuilder builder;
    std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    if (!reader) {
        return false;
    }

    bool parsed = false;
    FILE* fp = std::fopen(path, "r");
    auto* outBuf = static_cast<char*>(std::malloc(kMaxUnzipSize));
    if (fp != nullptr && outBuf != nullptr && getUnzipCarrierData(fp, outBuf)) {
        const size_t len = std::strlen(outBuf);
        parsed = reader->parse(outBuf, outBuf + len, outRoot, nullptr);
    } else if (allowPlaintextFallback) {
        std::ifstream ifs(path, std::ios::binary);
        if (ifs.is_open()) {
            std::ostringstream oss;
            oss << ifs.rdbuf();
            const std::string content = oss.str();
            parsed = reader->parse(content.data(), content.data() + content.size(), outRoot,
                                   nullptr);
        }
    }

    if (fp != nullptr) {
        std::fclose(fp);
    }
    std::free(outBuf);
    return parsed;
}

void collectFeatureMap(const Json::Value& featureObj,
                       std::map<std::string, std::string>* outFeatures,
                       std::string* carrierGroupOverride) {
    if (!featureObj.isObject() || outFeatures == nullptr) {
        return;
    }

    for (const std::string& key : featureObj.getMemberNames()) {
        std::string val = stripNewlines(featureObj[key].asString());
        if (carrierGroupOverride != nullptr && key == kCarrierGroupKey) {
            *carrierGroupOverride = val;
        }
        outFeatures->emplace(key, std::move(val));
    }
}

void loadCustomerFeatures(const Json::Value& root, const std::string& carrierGroup,
                          std::map<std::string, std::string>* outFeatures) {
    if (!root.isObject() || !root.isMember("customer")) {
        return;
    }

    const Json::Value& customers = root["customer"];
    if (!customers.isArray()) {
        return;
    }

    for (const Json::Value& entry : customers) {
        if (!entry.isObject()) {
            continue;
        }
        if (entry["carrier_group"].asString() == carrierGroup) {
            collectFeatureMap(entry["feature"], outFeatures, nullptr);
            break;
        }
    }
}

bool parseDecimalInt(const std::string& text, int* outVal) {
    if (text.empty() || outVal == nullptr) {
        return false;
    }
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str()) {
        return false;
    }
    *outVal = static_cast<int>(parsed);
    return true;
}

}  // namespace

void carrierDecode(char* data, int len) {
    if (data == nullptr || len <= 0) {
        return;
    }

    for (int i = 0; i < len; ++i) {
        const uint8_t shift = kRotateTable[i & 0xff] & 7;
        const uint8_t byte = static_cast<uint8_t>(data[i]);
        const uint8_t rotated = static_cast<uint8_t>((byte << shift) | (byte >> ((8 - shift) & 7)));
        data[i] = static_cast<char>(rotated ^ kXorTable[i & 0xff]);
    }
}

int uncompressCarrierGz(const unsigned char* src, int srcLen, unsigned char* dst, int* dstLen) {
    if (src == nullptr || dst == nullptr || dstLen == nullptr || srcLen <= 0 || *dstLen <= 0) {
        return -1;
    }

    z_stream zs = {};
    zs.next_in = const_cast<Bytef*>(src);
    zs.avail_in = static_cast<uInt>(srcLen);
    zs.next_out = dst;
    zs.avail_out = static_cast<uInt>(*dstLen);

    int ret = -1;
    if (inflateInit2(&zs, 15 + 16) == Z_OK && inflate(&zs, Z_FINISH) == Z_STREAM_END) {
        *dstLen = static_cast<int>(zs.total_out);
        ret = *dstLen;
    }
    inflateEnd(&zs);
    return ret;
}

bool getUnzipCarrierData(FILE* fp, char* outBuf) {
    if (fp == nullptr || outBuf == nullptr) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "getUnzipCarrierData : fp is NULL");
        return false;
    }

    if (std::fseek(fp, 0, SEEK_END) != 0) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "getUnzipCarrierData : fseek error");
        std::rewind(fp);
        return false;
    }

    const long fileSize = std::ftell(fp);
    std::rewind(fp);
    if (fileSize <= 0) {
        return false;
    }

    auto* srcBuf = static_cast<char*>(std::malloc(static_cast<size_t>(fileSize)));
    if (srcBuf == nullptr) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "getUnzipCarrierData : src malloc failed");
        return false;
    }

    if (std::fread(srcBuf, 1, static_cast<size_t>(fileSize), fp) != static_cast<size_t>(fileSize)) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "getUnzipCarrierData : read size error");
        std::free(srcBuf);
        return false;
    }

    carrierDecode(srcBuf, static_cast<int>(fileSize));

    int outLen = static_cast<int>(kMaxUnzipSize - 1);
    const int unzipped = uncompressCarrierGz(reinterpret_cast<const unsigned char*>(srcBuf),
                                             static_cast<int>(fileSize),
                                             reinterpret_cast<unsigned char*>(outBuf), &outLen);
    std::free(srcBuf);

    if (unzipped > 0) {
        outBuf[unzipped] = '\0';
        return true;
    }

    __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                        "getUnzipCarrierData : decoding and unzip failed");
    return false;
}

SemNativeCarrierFeature* SemNativeCarrierFeature::_carrierinstance = nullptr;

SemNativeCarrierFeature::SemNativeCarrierFeature() {
    mDebugEnabled = isDebugEnabled();
    mTestEnabled = isTestEnabled();

    const int simCount = readSimCount();
    for (int slot = 0; slot < simCount; ++slot) {
        initProperties(slot);
        _loadDefaultFeatures(slot);
        _loadCarrierFeatures(slot);
        _loadLastFeatures(slot);
    }
}

SemNativeCarrierFeature::~SemNativeCarrierFeature() {
    if (_carrierinstance == this) {
        _carrierinstance = nullptr;
    }
}

SemNativeCarrierFeature* SemNativeCarrierFeature::getInstance() {
    __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "getInstance");
    std::lock_guard<std::mutex> lock(gInstanceMutex);
    if (_carrierinstance == nullptr) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "_carrierinstance is null");
        _carrierinstance = new SemNativeCarrierFeature();
    }
    return _carrierinstance;
}

bool SemNativeCarrierFeature::isDebugEnabled() {
    char debugLevel[PROPERTY_VALUE_MAX] = {};
    char productShip[PROPERTY_VALUE_MAX] = {};
    property_get("ro.vendor.boot.debug_level", debugLevel, "");
    property_get("ro.vendor.product_ship", productShip, "false");
    return std::strcmp(debugLevel, "0x4948") == 0 && std::strcmp(productShip, "true") != 0;
}

bool SemNativeCarrierFeature::isTestEnabled() {
    char productShip[PROPERTY_VALUE_MAX] = {};
    property_get("ro.vendor.product_ship", productShip, "false");
    return std::strcmp(productShip, "true") != 0;
}

int SemNativeCarrierFeature::readSimCount() {
    char nwPath2[PROPERTY_VALUE_MAX] = {};
    property_get("mdc.vendor.nw_path2", nwPath2, "UKN");
    return std::strcmp(nwPath2, "UKN") == 0 ? 1 : 2;
}

void SemNativeCarrierFeature::initProperties(int slot) {
    if (slot == 0) {
        property_get("mdc.vendor.nw_path", mNwPath[0], "-1");
        property_get("persist.sys.nw_path", mPersistNwPath[0], "-1");
        property_get("mdc.sys.sec_feature", mSecFeature[0], "-1");
        property_get("mdc.omc.update_version", mOmcUpdateVersion[0], "-1");
    } else {
        property_get("mdc.vendor.nw_path2", mNwPath[1], "-1");
        property_get("persist.sys.nw_path2", mPersistNwPath[1], "-1");
        property_get("mdc.sys.sec_feature2", mSecFeature[1], "-1");
        property_get("mdc.omc.update_version", mOmcUpdateVersion[1], "-1");
    }
}

int SemNativeCarrierFeature::_loadDefaultFeatures(int slot) {
    const std::string path = getFeaturePath(slot, false);
    if (access(path.c_str(), F_OK) != 0) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "cannot access : %s\n", path.c_str());
        return -1;
    }

    __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "fDefaultFilePath : %s\n", path.c_str());

    Json::Value root;
    if (!parseJsonFile(path.c_str(), mTestEnabled, &root)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "Fail to parse CarrierFeature  isTestEnabled : %s",
                            mTestEnabled ? "true" : "false");
        return -1;
    }

    std::map<std::string, std::string> features;
    loadCustomerFeatures(root, getCarrierGroup(slot), &features);
    mDefaultFeatures[slot] = std::move(features);
    return 0;
}

int SemNativeCarrierFeature::_loadCarrierFeatures(int slot) {
    const int parentCid = getParentCarrierId(slot, true);
    if (parentCid == 0 || parentCid == -1) {
        return -1;
    }

    const std::string path = getFeaturePath(slot, false);
    if (access(path.c_str(), F_OK) != 0) {
        return -1;
    }

    __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "fSpecificFilePath : %s\n", path.c_str());

    Json::Value root;
    if (!parseJsonFile(path.c_str(), mTestEnabled, &root)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "Fail to parse CarrierFeature  isTestEnabled : %s",
                            mTestEnabled ? "true" : "false");
        return -1;
    }

    std::string carrierGroup = getCarrierGroup(slot);
    std::map<std::string, std::string> specificFeatures;
    std::map<std::string, std::string> mergedFeatures;

    if (root.isObject() && root.isMember("specific") && root["specific"].isArray()) {
        const std::string targetCid = std::to_string(parentCid);
        for (const Json::Value& entry : root["specific"]) {
            if (!entry.isObject()) {
                continue;
            }
            if (entry["canonical_id"].asString() == targetCid) {
                collectFeatureMap(entry["feature"], &specificFeatures, &carrierGroup);
                mParentCarrierIds[slot] = parentCid;
                break;
            }
        }
    }

    loadCustomerFeatures(root, carrierGroup, &mergedFeatures);
    for (const auto& [key, value] : specificFeatures) {
        mergedFeatures[key] = value;
    }

    mCarrierFeatures[slot] = std::move(mergedFeatures);
    return 0;
}

int SemNativeCarrierFeature::_loadLastFeatures(int slot) {
    const int parentCid = getParentCarrierId(slot, true);
    if (parentCid == 0 || parentCid == -1) {
        return -1;
    }

    const std::string path = getFeaturePath(slot, true);
    if (access(path.c_str(), F_OK) != 0) {
        return -1;
    }

    __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "fLastFilePath : %s\n", path.c_str());

    Json::Value root;
    if (!parseJsonFile(path.c_str(), mTestEnabled, &root)) {
        __android_log_print(ANDROID_LOG_ERROR, kLogTag,
                            "Fail to parse CarrierFeature  isTestEnabled : %s",
                            mTestEnabled ? "true" : "false");
        return -1;
    }

    std::string carrierGroup = getLastCarrierGroup(slot);
    std::map<std::string, std::string> specificFeatures;
    std::map<std::string, std::string> mergedFeatures;

    if (root.isObject() && root.isMember("specific") && root["specific"].isArray()) {
        const std::string targetCid = std::to_string(parentCid);
        for (const Json::Value& entry : root["specific"]) {
            if (!entry.isObject()) {
                continue;
            }
            if (entry["canonical_id"].asString() == targetCid) {
                collectFeatureMap(entry["feature"], &specificFeatures, &carrierGroup);
                break;
            }
        }
    }

    loadCustomerFeatures(root, carrierGroup, &mergedFeatures);
    for (const auto& [key, value] : specificFeatures) {
        mergedFeatures[key] = value;
    }

    mLastFeatures[slot] = std::move(mergedFeatures);
    return 0;
}

std::string SemNativeCarrierFeature::getFeaturePath(int slot, bool checkLastSim) {
    char nwPath[PROPERTY_VALUE_MAX] = {};
    char basePath[PROPERTY_VALUE_MAX] = {};
    const char* updateFile = kCarrierFeatureFile;

    if (slot == 0) {
        property_get("mdc.vendor.nw_path", nwPath, "UKN");
        if (checkLastSim) {
            property_get("persist.sys.nw_path", basePath, nwPath);
            updateFile = kLastCarrierFeatureFile;
        } else {
            std::strncpy(basePath, nwPath, sizeof(basePath) - 1);
        }
    } else {
        property_get("mdc.vendor.nw_path2", nwPath, "UKN");
        if (checkLastSim) {
            property_get("persist.sys.nw_path2", basePath, nwPath);
            updateFile = kLastCarrierFeatureFile;
        } else {
            std::strncpy(basePath, nwPath, sizeof(basePath) - 1);
        }
    }

    std::string defaultPath = std::string(basePath) + "/" + kCarrierFeatureFile;
    std::string updatePath =
            std::string(kOmrCarrierDir) + "/" + std::to_string(slot) + "/" + updateFile;

    if (access(defaultPath.c_str(), F_OK) == 0 && access(updatePath.c_str(), F_OK) == 0) {
        int defaultVer = -1;
        int defaultMappedVer = -1;
        int updateVer = -1;
        int updateMappedVer = -1;

        checkFeatureVersion(slot, defaultPath.data(), defaultVer, defaultMappedVer, checkLastSim);
        const bool updateValid = checkFeatureVersion(slot, updatePath.data(), updateVer,
                                                     updateMappedVer, checkLastSim);

        if (mDebugEnabled) {
            __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                                "[getFeaturePath] CarrierFeature versions : %d/%d/%d/%d",
                                defaultVer, defaultMappedVer, updateVer, updateMappedVer);
        }

        if (updateValid && (defaultMappedVer / 10000 <= updateMappedVer / 10000) &&
            defaultVer <= updateVer) {
            return (defaultVer == updateVer) ? defaultPath : updatePath;
        }

        __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                            "[getFeaturePath] remove update CarrierFeature : %d",
                            updateValid ? 1 : 0);
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                            "[getFeaturePath] CarrierFeature versions : %d/%d/%d/%d", defaultVer,
                            defaultMappedVer, updateVer, updateMappedVer);
        removeFile(updatePath.c_str());
    }

    return defaultPath;
}

std::string SemNativeCarrierFeature::getCarrierGroup(int slot) {
    char salesCode[PROPERTY_VALUE_MAX] = {};
    char matchedCode[PROPERTY_VALUE_MAX] = {};
    property_get("ro.csc.sales_code", salesCode, "UKN");
    property_get("mdc.matched_code", matchedCode, salesCode);
    if (slot == 1) {
        property_get("mdc.matched_code2", matchedCode, salesCode);
    }
    return std::string(matchedCode);
}

std::string SemNativeCarrierFeature::getLastCarrierGroup(int slot) {
    char salesCode[PROPERTY_VALUE_MAX] = {};
    char matchedCode[PROPERTY_VALUE_MAX] = {};
    property_get("ro.csc.sales_code", salesCode, "UKN");
    property_get("persist.sys.matched_code", matchedCode, salesCode);
    if (slot == 1) {
        property_get("persist.sys.matched_code2", matchedCode, salesCode);
    }
    return std::string(matchedCode);
}

int SemNativeCarrierFeature::getParentCarrierId(int slot, bool checkLastSim) {
    const char* prop = nullptr;
    if (slot == 0) {
        prop = checkLastSim ? "persist.sys.sec_pcid" : "mdc.sys.sec_pcid";
    } else {
        prop = checkLastSim ? "persist.sys.sec_pcid2" : "mdc.sys.sec_pcid2";
    }

    char val[PROPERTY_VALUE_MAX] = {};
    property_get(prop, val, "0");
    const int pcid = std::atoi(val);
    return (pcid == -1) ? 0 : pcid;
}

int SemNativeCarrierFeature::getCarrierId(int slot, bool checkLastSim) {
    const char* prop = nullptr;
    if (slot == 0) {
        prop = checkLastSim ? "persist.sys.sec_cid" : "mdc.sys.sec_cid";
    } else {
        prop = checkLastSim ? "persist.sys.sec_cid2" : "mdc.sys.sec_cid2";
    }

    char val[PROPERTY_VALUE_MAX] = {};
    property_get(prop, val, "-1");
    return std::atoi(val);
}

bool SemNativeCarrierFeature::checkFeatureVersion(int slot, char* path, int& version,
                                                  int& mappedCidVersion, bool checkLastSim) {
    bool valid = false;
    Json::Value root;
    if (parseJsonFile(path, true, &root) && root.isObject()) {
        const Json::Value& verVal = root["version"];
        const Json::Value& mappedVal = root["mapped_cid_version"];
        const Json::Value& customerVal = root["customer"];

        if (!verVal.isNull()) {
            parseDecimalInt(verVal.asString(), &version);
        }
        if (!mappedVal.isNull()) {
            parseDecimalInt(mappedVal.asString(), &mappedCidVersion);
        }
        if (!customerVal.isNull() && customerVal.isArray()) {
            const std::string group =
                    checkLastSim ? getLastCarrierGroup(slot) : getCarrierGroup(slot);
            for (const Json::Value& entry : customerVal) {
                if (entry.isObject() && entry["carrier_group"].asString() == group) {
                    valid = true;
                }
            }
        }
    }

    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getFeatureVersion] version : %d",
                            version);
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                            "[getFeatureVersion] mapped cid version : %d", mappedCidVersion);
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getFeatureVersion] valid version : %s",
                            valid ? "true" : "false");
    }

    return valid;
}

void SemNativeCarrierFeature::removeFile(const char* path) {
    if (path == nullptr) {
        return;
    }
    __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[removeFile] remove path : %s\n", path);
    if (std::remove(path) == 0) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "Success to remove file");
    } else {
        std::perror("Fail to remove file");
    }
}

bool SemNativeCarrierFeature::setLastCodeIfChanged(char* currentCode, char* lastCode) {
    if (currentCode == nullptr || lastCode == nullptr) {
        return false;
    }
    if (std::strcmp(currentCode, lastCode) != 0) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag,
                            "[setLastCodeIfChanged] Reload feature  lastCode : %s, currentCode : "
                            "%s\n",
                            lastCode, currentCode);
        std::strncpy(lastCode, currentCode, static_cast<size_t>(mPropMaxLen - 1));
        lastCode[mPropMaxLen - 1] = '\0';
        return true;
    }
    return false;
}

bool SemNativeCarrierFeature::needLoadFeature(int slot) {
    char nwPath[PROPERTY_VALUE_MAX] = {};
    char persistNwPath[PROPERTY_VALUE_MAX] = {};
    char secFeature[PROPERTY_VALUE_MAX] = {};
    char omcUpdateVersion[PROPERTY_VALUE_MAX] = {};

    const int idx = (slot == 0) ? 0 : 1;
    if (slot == 0) {
        property_get("mdc.vendor.nw_path", nwPath, "-1");
        property_get("persist.sys.nw_path", persistNwPath, "-1");
        property_get("mdc.sys.sec_feature", secFeature, "-1");
    } else {
        property_get("mdc.vendor.nw_path2", nwPath, "-1");
        property_get("persist.sys.nw_path2", persistNwPath, "-1");
        property_get("mdc.sys.sec_feature2", secFeature, "-1");
    }
    property_get("mdc.omc.update_version", omcUpdateVersion, "-1");

    const bool changed1 = setLastCodeIfChanged(nwPath, mNwPath[idx]);
    const bool changed2 = setLastCodeIfChanged(persistNwPath, mPersistNwPath[idx]);
    const bool changed3 = setLastCodeIfChanged(secFeature, mSecFeature[idx]);
    const bool changed4 = setLastCodeIfChanged(omcUpdateVersion, mOmcUpdateVersion[idx]);
    return changed1 || changed2 || changed3 || changed4;
}

bool SemNativeCarrierFeature::isFeatureChanged(int slot) {
    if (needLoadFeature(slot)) {
        return true;
    }

    const auto it = mParentCarrierIds.find(slot);
    if (it != mParentCarrierIds.end()) {
        return it->second != getParentCarrierId(slot, true);
    }
    return false;
}

const char* SemNativeCarrierFeature::get(int slot, const char* key, bool checkLastSim) {
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[get] slot:%d key:%s checkLastSim:%d",
                            slot, key != nullptr ? key : "(null)", checkLastSim ? 1 : 0);
    }

    if (slot < 0 || slot >= kMaxSimSlots || key == nullptr) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[get] slot should be 0 or 1");
        return nullptr;
    }

    std::lock_guard<std::mutex> lock(gFeatureMutex);

    if (isFeatureChanged(slot)) {
        _loadDefaultFeatures(slot);
        _loadCarrierFeatures(slot);
        _loadLastFeatures(slot);
    }

    const std::string keyStr(key);

    if (checkLastSim) {
        const auto slotIt = mLastFeatures.find(slot);
        if (slotIt != mLastFeatures.end()) {
            const auto featIt = slotIt->second.find(keyStr);
            if (featIt != slotIt->second.end()) {
                return featIt->second.c_str();
            }
        }
    } else {
        const auto pcidIt = mParentCarrierIds.find(slot);
        if (pcidIt != mParentCarrierIds.end() && pcidIt->second != 0 &&
            pcidIt->second == getParentCarrierId(slot, false)) {
            const auto slotIt = mCarrierFeatures.find(slot);
            if (slotIt != mCarrierFeatures.end()) {
                const auto featIt = slotIt->second.find(keyStr);
                if (featIt != slotIt->second.end()) {
                    return featIt->second.c_str();
                }
            }
        }
    }

    const auto defaultSlotIt = mDefaultFeatures.find(slot);
    if (defaultSlotIt != mDefaultFeatures.end()) {
        const auto featIt = defaultSlotIt->second.find(keyStr);
        if (featIt != defaultSlotIt->second.end()) {
            return featIt->second.c_str();
        }
    }

    return nullptr;
}

bool SemNativeCarrierFeature::getEnableStatus(int slot, const char* key, bool defaultValue,
                                              bool checkLastSim) {
    const char* val = get(slot, key, checkLastSim);
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getEnableStatus] key:%s value:%s",
                            key != nullptr ? key : "(null)", val != nullptr ? val : "(null)");
    }
    if (val != nullptr) {
        if (std::strcmp(val, "true") == 0 || std::strcmp(val, "TRUE") == 0) {
            return true;
        }
        if (std::strcmp(val, "false") == 0 || std::strcmp(val, "FALSE") == 0) {
            return false;
        }
    }
    return defaultValue;
}

const char* SemNativeCarrierFeature::getString(int slot, const char* key, const char* defaultValue,
                                               bool checkLastSim) {
    const char* val = get(slot, key, checkLastSim);
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getString] key:%s value:%s",
                            key != nullptr ? key : "(null)", val != nullptr ? val : "(null)");
    }
    return (val != nullptr) ? val : defaultValue;
}

int SemNativeCarrierFeature::getInt(int slot, const char* key, int defaultValue,
                                    bool checkLastSim) {
    const char* val = get(slot, key, checkLastSim);
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getInt] key:%s value:%s",
                            key != nullptr ? key : "(null)", val != nullptr ? val : "(null)");
    }
    return (val != nullptr) ? std::atoi(val) : defaultValue;
}

double SemNativeCarrierFeature::getDouble(int slot, const char* key, double defaultValue,
                                          bool checkLastSim) {
    const char* val = get(slot, key, checkLastSim);
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getDouble] key:%s value:%s",
                            key != nullptr ? key : "(null)", val != nullptr ? val : "(null)");
    }
    return (val != nullptr) ? std::atof(val) : defaultValue;
}

long SemNativeCarrierFeature::getLong(int slot, const char* key, long defaultValue,
                                      bool checkLastSim) {
    const char* val = get(slot, key, checkLastSim);
    if (mDebugEnabled) {
        __android_log_print(ANDROID_LOG_DEBUG, kLogTag, "[getLong] key:%s value:%s",
                            key != nullptr ? key : "(null)", val != nullptr ? val : "(null)");
    }
    return (val != nullptr) ? std::atol(val) : defaultValue;
}
