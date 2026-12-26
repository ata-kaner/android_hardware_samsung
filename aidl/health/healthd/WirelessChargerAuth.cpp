/*
 * Copyright (C) 2026 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "WirelessChargerAuth"

#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>
#include <string>

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include "samsung-health/WirelessChargerAuth.h"

using ::aidl::android::hardware::health::HealthInfo;
using ::android::base::ParseUint;
using ::android::base::ReadFileToString;
using ::android::base::Trim;

namespace hardware {
namespace samsung {
namespace health {

namespace {

struct BattMiscIoctl {
    uint32_t cmd;
    uint32_t length;
    void* data;
};

constexpr unsigned long kBattMiscIoctlCmd = _IOWR('B', 0x00, BattMiscIoctl);
constexpr uint32_t kCmdWrite = 0x0001a020;
constexpr uint32_t kCmdRead = 0x0101a020;
constexpr size_t kMaxReadLen = 236;

constexpr uint32_t kMiscAuthReqBit = 1u << 9;
constexpr uint32_t kMiscAuthRespBit = 1u << 10;

// SEC 2 secp160r1 parameters and Samsung wireless charger root public key.
constexpr const char* kSecp160r1P = "ffffffffffffffffffffffffffffffff7fffffff";
constexpr const char* kSecp160r1A = "ffffffffffffffffffffffffffffffff7ffffffc";
constexpr const char* kSecp160r1B = "1c97befc54bd7a8b65acf89f81d4d4adc565fa45";
constexpr const char* kSecp160r1N = "0100000000000000000001f4c8f927aed3ca752257";
constexpr const char* kSecp160r1Gx = "4a96b5688ef573284664698968c38bb913cbfc82";
constexpr const char* kSecp160r1Gy = "23a628553168947d59dcc912042351377ac5fb32";

constexpr uint8_t kSamsungRootPubKey[41] = {
        0x04, 0x51, 0xad, 0x62, 0x6d, 0x15, 0x66, 0x2c, 0x30, 0xa9, 0x03, 0xa8, 0x19, 0x31,
        0xe9, 0xf0, 0xc1, 0x08, 0x83, 0xed, 0x3b, 0x5e, 0x1b, 0x20, 0x93, 0x30, 0xd0, 0xc9,
        0xa1, 0xdc, 0xc5, 0x8d, 0xce, 0x36, 0xd6, 0xe7, 0x24, 0x1a, 0x0d, 0xf6, 0xfb,
};

bssl::UniquePtr<BIGNUM> HexToBn(const char* hex) {
    BIGNUM* raw = nullptr;
    if (!BN_hex2bn(&raw, hex)) {
        return nullptr;
    }
    return bssl::UniquePtr<BIGNUM>(raw);
}

bssl::UniquePtr<EC_GROUP> CreateSecp160r1Group() {
    bssl::UniquePtr<BN_CTX> ctx(BN_CTX_new());
    auto p = HexToBn(kSecp160r1P);
    auto a = HexToBn(kSecp160r1A);
    auto b = HexToBn(kSecp160r1B);
    auto n = HexToBn(kSecp160r1N);
    auto gx = HexToBn(kSecp160r1Gx);
    auto gy = HexToBn(kSecp160r1Gy);
    if (!ctx || !p || !a || !b || !n || !gx || !gy) {
        return nullptr;
    }

    bssl::UniquePtr<EC_GROUP> group(
            EC_GROUP_new_curve_GFp(p.get(), a.get(), b.get(), ctx.get()));
    if (!group) {
        return nullptr;
    }

    bssl::UniquePtr<EC_POINT> gen(EC_POINT_new(group.get()));
    if (!gen ||
        !EC_POINT_set_affine_coordinates_GFp(group.get(), gen.get(), gx.get(), gy.get(),
                                             ctx.get()) ||
        !EC_GROUP_set_generator(group.get(), gen.get(), n.get(), BN_value_one())) {
        return nullptr;
    }
    return group;
}

bool VerifyEcdsaSha1(const uint8_t pubkey_oct[41], const uint8_t* msg, size_t msg_len,
                     const uint8_t sig_r[21], const uint8_t sig_s[21]) {
    auto group = CreateSecp160r1Group();
    bssl::UniquePtr<BN_CTX> ctx(BN_CTX_new());
    if (!group || !ctx) {
        return false;
    }

    bssl::UniquePtr<EC_POINT> point(EC_POINT_new(group.get()));
    bssl::UniquePtr<EC_KEY> key(EC_KEY_new());
    if (!point || !key ||
        !EC_POINT_oct2point(group.get(), point.get(), pubkey_oct, 41, ctx.get()) ||
        !EC_KEY_set_group(key.get(), group.get()) ||
        !EC_KEY_set_public_key(key.get(), point.get())) {
        return false;
    }

    uint8_t digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    if (!EVP_Digest(msg, msg_len, digest, &digest_len, EVP_sha1(), nullptr)) {
        return false;
    }

    bssl::UniquePtr<ECDSA_SIG> sig(ECDSA_SIG_new());
    BIGNUM* r = BN_bin2bn(sig_r, 21, nullptr);
    BIGNUM* s = BN_bin2bn(sig_s, 21, nullptr);
    if (!sig || !r || !s || !ECDSA_SIG_set0(sig.get(), r, s)) {
        BN_free(r);
        BN_free(s);
        return false;
    }

    return ECDSA_do_verify(digest, digest_len, sig.get(), key.get()) == 1;
}

}  // namespace

WirelessChargerAuth::WirelessChargerAuth() {}

WirelessChargerAuth::~WirelessChargerAuth() {
    CloseDevice();
}

bool WirelessChargerAuth::OpenDevice() {
    if (fd_ >= 0) {
        return true;
    }
    fd_ = open(kBattMiscDev, O_RDWR | O_CLOEXEC);
    if (fd_ < 0) {
        PLOG(ERROR) << "Failed to open " << kBattMiscDev;
        return false;
    }
    return true;
}

void WirelessChargerAuth::CloseDevice() {
    if (fd_ >= 0) {
        close(fd_);
        fd_ = -1;
    }
}

int WirelessChargerAuth::IoctlWrite(const uint8_t* data, size_t len) {
    if (!OpenDevice()) {
        return -1;
    }
    BattMiscIoctl req = {
            .cmd = kCmdWrite,
            .length = static_cast<uint32_t>(len),
            .data = const_cast<uint8_t*>(data),
    };
    return ioctl(fd_, kBattMiscIoctlCmd, &req);
}

bool WirelessChargerAuth::IoctlRead(std::vector<uint8_t>* out, bool* sw_ok) {
    *sw_ok = false;
    out->clear();
    if (!OpenDevice()) {
        return false;
    }
    uint8_t buf[kMaxReadLen] = {};
    BattMiscIoctl req = {
            .cmd = kCmdRead,
            .length = static_cast<uint32_t>(kMaxReadLen),
            .data = buf,
    };
    int ret = ioctl(fd_, kBattMiscIoctlCmd, &req);
    if (ret < 2 || static_cast<size_t>(ret) > kMaxReadLen) {
        return false;
    }
    out->assign(buf, buf + ret);
    *sw_ok = (buf[ret - 2] == 0x90 && buf[ret - 1] == 0x00);
    return true;
}

bool WirelessChargerAuth::VerifyCertificate(const uint8_t pubkey[40], const uint8_t sig_r[21],
                                            const uint8_t sig_s[21]) {
    return VerifyEcdsaSha1(kSamsungRootPubKey, pubkey, 40, sig_r, sig_s);
}

bool WirelessChargerAuth::VerifyRandSignature(const uint8_t pubkey[40],
                                              const uint8_t challenge[16],
                                              const uint8_t sig_r[21], const uint8_t sig_s[21]) {
    uint8_t oct[41];
    oct[0] = 0x04;
    std::memcpy(oct + 1, pubkey, 40);
    return VerifyEcdsaSha1(oct, challenge, 16, sig_r, sig_s);
}

void WirelessChargerAuth::RequestPubKey() {
    stage_ = 1;
    const uint8_t apdu[5] = {0x00, 0x16, 0x00, 0x00, 0x52};
    if (IoctlWrite(apdu, sizeof(apdu)) != static_cast<int>(sizeof(apdu))) {
        LOG(ERROR) << "Failed to request wireless charger public key";
        stage_ = 0;
        CloseDevice();
    }
}

void WirelessChargerAuth::HandleCertResponse() {
    stage_ = 2;
    std::vector<uint8_t> resp;
    bool sw_ok = false;
    if (!IoctlRead(&resp, &sw_ok) || !sw_ok || resp.size() < 84) {
        LOG(ERROR) << "Invalid certificate response";
        stage_ = 0;
        CloseDevice();
        return;
    }

    std::memcpy(charger_pubkey_, resp.data(), 40);
    if (!VerifyCertificate(charger_pubkey_, resp.data() + 40, resp.data() + 61)) {
        LOG(ERROR) << "Wireless charger certificate verification failed";
        stage_ = 0;
        CloseDevice();
        return;
    }

    if (RAND_bytes(challenge_, sizeof(challenge_)) != 1) {
        LOG(ERROR) << "RAND_bytes failed";
        stage_ = 0;
        CloseDevice();
        return;
    }

    stage_ = 3;
    uint8_t apdu[21] = {0x00, 0x76, 0x00, 0x00, 0x10};
    std::memcpy(apdu + 5, challenge_, sizeof(challenge_));
    if (IoctlWrite(apdu, sizeof(apdu)) != static_cast<int>(sizeof(apdu))) {
        LOG(ERROR) << "Failed to send wireless charger challenge";
        stage_ = 0;
        CloseDevice();
    }
}

void WirelessChargerAuth::HandleChallengeResponse() {
    stage_ = 4;
    std::vector<uint8_t> resp;
    bool sw_ok = false;
    if (IoctlRead(&resp, &sw_ok) && sw_ok && resp.size() >= 44 &&
        VerifyRandSignature(charger_pubkey_, challenge_, resp.data(), resp.data() + 21)) {
        const uint8_t pass = 0x01;
        IoctlWrite(&pass, sizeof(pass));
        LOG(INFO) << "Wireless charger authentication succeeded";
    } else {
        LOG(WARNING) << "Wireless charger challenge verification failed";
    }
    stage_ = 0;
    CloseDevice();
}

void WirelessChargerAuth::Update(const HealthInfo& health_info) {
    bool wireless = health_info.chargerWirelessOnline;
    if (!wireless) {
        if (prev_wireless_) {
            stage_ = 0;
            CloseDevice();
        }
        prev_wireless_ = false;
        return;
    }
    prev_wireless_ = true;

    std::string val;
    uint32_t misc_event = 0;
    if (!ReadFileToString(kMiscEventSysfs, &val) || !ParseUint(Trim(val), &misc_event)) {
        return;
    }
    if (misc_event == prev_misc_event_) {
        return;
    }
    prev_misc_event_ = misc_event;

    if ((misc_event & kMiscAuthReqBit) && stage_ == 0) {
        RequestPubKey();
    } else if (misc_event & kMiscAuthRespBit) {
        if (stage_ == 1) {
            HandleCertResponse();
        } else if (stage_ == 3) {
            HandleChallengeResponse();
        }
    }
}

}  // namespace health
}  // namespace samsung
}  // namespace hardware
