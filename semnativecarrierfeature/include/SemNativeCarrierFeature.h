/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdio>
#include <map>
#include <string>

void carrierDecode(char* data, int len);
int uncompressCarrierGz(const unsigned char* src, int srcLen, unsigned char* dst, int* dstLen);
bool getUnzipCarrierData(FILE* fp, char* outBuf);

class SemNativeCarrierFeature {
  public:
    static SemNativeCarrierFeature* getInstance();

    bool isDebugEnabled();
    bool isTestEnabled();
    int readSimCount();

    std::string getFeaturePath(int slot, bool checkLastSim);
    std::string getCarrierGroup(int slot);
    std::string getLastCarrierGroup(int slot);
    int getParentCarrierId(int slot, bool checkLastSim);
    int getCarrierId(int slot, bool checkLastSim);
    bool isFeatureChanged(int slot);

    const char* get(int slot, const char* key, bool checkLastSim);
    bool getEnableStatus(int slot, const char* key, bool defaultValue, bool checkLastSim);
    const char* getString(int slot, const char* key, const char* defaultValue, bool checkLastSim);
    int getInt(int slot, const char* key, int defaultValue, bool checkLastSim);
    double getDouble(int slot, const char* key, double defaultValue, bool checkLastSim);
    long getLong(int slot, const char* key, long defaultValue, bool checkLastSim);

  private:
    static constexpr int kMaxSimSlots = 2;
    static constexpr int kPropValueMax = 92;

    SemNativeCarrierFeature();
    ~SemNativeCarrierFeature();

    void initProperties(int slot);
    int _loadDefaultFeatures(int slot);
    int _loadCarrierFeatures(int slot);
    int _loadLastFeatures(int slot);
    bool checkFeatureVersion(int slot, char* path, int& version, int& mappedCidVersion,
                             bool checkLastSim);
    void removeFile(const char* path);
    bool needLoadFeature(int slot);
    bool setLastCodeIfChanged(char* currentCode, char* lastCode);

    static SemNativeCarrierFeature* _carrierinstance;

    std::map<int, std::map<std::string, std::string>> mDefaultFeatures;
    std::map<int, std::map<std::string, std::string>> mCarrierFeatures;
    std::map<int, std::map<std::string, std::string>> mLastFeatures;
    std::map<int, int> mParentCarrierIds;
    int mPropMaxLen = kPropValueMax;
    char mNwPath[kMaxSimSlots][kPropValueMax] = {};
    char mPersistNwPath[kMaxSimSlots][kPropValueMax] = {};
    char mSecFeature[kMaxSimSlots][kPropValueMax] = {};
    char mOmcUpdateVersion[kMaxSimSlots][kPropValueMax] = {};
    bool mDebugEnabled = false;
    bool mTestEnabled = false;
};
