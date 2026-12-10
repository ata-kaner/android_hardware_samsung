/*
 * SPDX-FileCopyrightText: 2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <samsung_ril/structs.h>

#include <cstddef>
#include <cstdint>

// Entry passed to SEC_REQUEST_OEM_SET_IMS_CALL_LIST (10004 / 0x2714, mapped by
// SecRequestId::ToReqId to internal id 10019 / 0x2723).
// Matches libsec-ril-impl's RIL_OemImsCall / ImsCall::SetData.
struct SecOemImsCall {
    int32_t state;
    int32_t type;
    int32_t isMT;
    int32_t isMpty;
    char* number;
};

static_assert(offsetof(SecOemImsCall, type) == 0x4);
static_assert(offsetof(SecOemImsCall, isMT) == 0x8);
static_assert(offsetof(SecOemImsCall, isMpty) == 0xc);
static_assert(offsetof(SecOemImsCall, number) == 0x10);
static_assert(sizeof(SecOemImsCall) == 0x18);

constexpr int kSecMaxImsCalls = 7;

// Matches libsec-ril-impl's RIL_OemImsCallList / ImsCallList(RIL_OemImsCallList const*).
struct SecOemImsCallList {
    int32_t count;
    SecOemImsCall calls[kSecMaxImsCalls];
};

static_assert(offsetof(SecOemImsCallList, calls) == 0x8);
static_assert(sizeof(SecOemImsCallList) == 0x8 + kSecMaxImsCalls * sizeof(SecOemImsCall));

// Bitmask for SecOemImsCall::type.
enum SecImsCallType : int32_t {
    SEC_IMS_CALL_TYPE_VOICE = 0x01,
    SEC_IMS_CALL_TYPE_VIDEO = 0x02,
    SEC_IMS_CALL_TYPE_EMERGENCY = 0x08,
    SEC_IMS_CALL_TYPE_WIFI = 0x10,
    SEC_IMS_CALL_TYPE_REMOTE_RINGBACK = 0x20,
};

// Samsung 7-byte IPC frame constants used over ISehRadioChannel (imsd / epdgd).
namespace sec_ipc {

constexpr size_t kHeaderSize = 7;

// Main commands
constexpr uint8_t kMainNet = 0x08;
constexpr uint8_t kMainGprs = 0x0D;
constexpr uint8_t kMainIil = 0x70;
constexpr uint8_t kMainGen = 0x80;

// General subcommands (kMainGen)
constexpr uint8_t kGenPhoneRes = 0x01;
constexpr uint16_t kGenErrNone = 0x8000;
constexpr uint16_t kGenErrInvalidState = 0x8005;

// IIL subcommands (kMainIil)
constexpr uint8_t kIilRegistration = 0x01;
constexpr uint8_t kIilPreference = 0x06;
constexpr uint8_t kIilSetDeregistration = 0x0B;
constexpr uint8_t kIilRetryOver = 0x0C;
constexpr uint8_t kIilSsacInfo = 0x0E;
constexpr uint8_t kIilImsSupportState = 0x10;
constexpr uint8_t kIilIsimLoaded = 0x11;
constexpr uint8_t kIilConnected = 0x12;
constexpr uint8_t kIilChangePreferredNetworkType = 0x15;
constexpr uint8_t kIilSipSuspend = 0x16;
constexpr uint8_t kIilVonrUserStatus = 0x21;

// EPDG subcommands
constexpr uint8_t kNetRegist = 0x05;       // kMainNet
constexpr uint8_t kGprsEpdgStatus = 0x16;  // kMainGprs

// Command types (TX: AP -> RIL)
constexpr uint8_t kCmdIndi = 0x01;
constexpr uint8_t kCmdResp = 0x02;
constexpr uint8_t kCmdNoti = 0x03;

// Command types (RX: RIL -> AP)
constexpr uint8_t kCmdExec = 0x01;
constexpr uint8_t kCmdGet = 0x02;
constexpr uint8_t kCmdSet = 0x03;
constexpr uint8_t kCmdCfrm = 0x04;
constexpr uint8_t kCmdEvent = 0x05;

// IPC_IIL_REGISTRATION body size (268 bytes)
constexpr size_t kIilRegistrationBodySize = 268;
constexpr size_t kIilPreferenceBodySize = 14;
constexpr size_t kNetRegistBodySize = 20;
constexpr size_t kGprsEpdgStatusBodySize = 9;

// RIL_REQUEST_OEM_HOOK_RAW payload to trigger UE-initiated EPS fallback.
// Main=0x02 (OEM_FUNCTION_ID_NETWORK), Sub=0x8C, Len=0x0005, Action=0x20.
constexpr uint8_t kOemEpsFallbackPayload[] = {0x02, 0x8C, 0x00, 0x05, 0x20};

}  // namespace sec_ipc
