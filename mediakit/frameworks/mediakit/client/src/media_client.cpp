/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "media_client.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <thread>
#include "media_errors.h"
#include "media_info_serde.h"
#include "media_log.h"
#include "media_clock.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"
#include "recorder_codec.h"
#include "hal_uart_api.h"
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
#include "intra_proc_messenger.h"
#else
#include "ipc_messenger.h"
#endif

namespace OHOS {
namespace Media {

namespace {
constexpr int32_t EXTRACT_WAIT_TIMEOUT_MS = 2000;
constexpr int32_t SEND_WAIT_TIMEOUT_MS = 2000;
constexpr int32_t QUERY_THROTTLE_MS = 200;

// SR20260920851362: owner bundle name is captured when the recorder creation
// call is made, then carried to the service in the create payload. Declared
// weak so images without ability_manager still link; on device the real
// symbol binds automatically. Layout matches ElementName.
typedef struct {
    char* deviceId;
    char* bundleName;
    char* abilityName;
} TopAbilityElement;

extern "C" TopAbilityElement* GetTopAbility() __attribute__((weak));
extern "C" void ClearElement(TopAbilityElement* element) __attribute__((weak));
extern "C" void DeleteElement(TopAbilityElement* element) __attribute__((weak));

std::string GetTopAbilityBundleName()
{
    if (GetTopAbility == nullptr) {
        return "";
    }
    TopAbilityElement* top = GetTopAbility();
    if (top == nullptr) {
        return "";
    }
    std::string bundle;
    if (top->bundleName != nullptr) {
        bundle = top->bundleName;
    }
    if (ClearElement != nullptr) {
        ClearElement(top);
    }
    if (DeleteElement != nullptr) {
        DeleteElement(top);
    }
    return bundle;
}

bool ReadPayloadI32(const std::vector<uint8_t>& payload, size_t& pos, int32_t& out)
{
    if (pos + sizeof(int32_t) > payload.size()) {
        return false;
    }
    uint32_t v = 0;
    for (size_t i = 0; i < sizeof(v); ++i) {
        v |= static_cast<uint32_t>(payload[pos + i]) << (8U * i);
    }
    out = static_cast<int32_t>(v);
    pos += sizeof(v);
    return true;
}

bool ReadPayloadI64(const std::vector<uint8_t>& payload, size_t& pos, int64_t& out)
{
    if (pos + sizeof(int64_t) > payload.size()) {
        return false;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < sizeof(v); ++i) {
        v |= static_cast<uint64_t>(payload[pos + i]) << (8U * i);
    }
    out = static_cast<int64_t>(v);
    pos += sizeof(v);
    return true;
}

bool ReadPayloadStr(const std::vector<uint8_t>& payload, size_t& pos, std::string& out)
{
    int32_t len = 0;
    if (!ReadPayloadI32(payload, pos, len) || len < 0 ||
        pos + static_cast<size_t>(len) > payload.size()) {
        return false;
    }
    out.assign(reinterpret_cast<const char*>(payload.data() + pos), static_cast<size_t>(len));
    pos += static_cast<size_t>(len);
    return true;
}

bool ParseSurfaceId(const std::string& surfaceInfo, uint64_t& outId)
{
    if (surfaceInfo.empty()) {
        return false;
    }
    char* end = nullptr;
    unsigned long long value = std::strtoull(surfaceInfo.c_str(), &end, 10);
    if (end == surfaceInfo.c_str() || value == 0) {
        return false;
    }
    outId = static_cast<uint64_t>(value);
    return true;
}

} // namespace

MediaClient::MediaClient() = default;

MediaClient::~MediaClient() = default;

MediaClient& MediaClient::GetInstance()
{
    static MediaClient inst;
    return inst;
}

void MediaClient::SetMessenger(std::shared_ptr<IMessageTransceiver> messenger)
{
    messenger_ = std::move(messenger);
    if (messenger_ != nullptr) {
        messenger_->SetReceiver(this);
    }
}

void MediaClient::SetCallerUid(int32_t uid)
{
    std::lock_guard<std::mutex> lk(mtx_);
    callerUid_ = uid;
}

void MediaClient::SetCallerTag(int32_t tag)
{
    // Member guarded by callerTagMtx_ (NOT thread_local): the liteOS-M mini
    // target has no TLS runtime, so any thread_local access faults (mcause 23
    // store access fault, observed at first CreateInstance on device). Callers
    // stamp the tag at each API entry, so a locked member is sufficient.
    std::lock_guard<std::mutex> lk(callerTagMtx_);
    callerTag_ = tag;
}

int32_t MediaClient::GetCallerTag() const
{
    std::lock_guard<std::mutex> lk(callerTagMtx_);
    return callerTag_;
}

std::shared_ptr<RecorderCallback> MediaClient::FindRecorderCallback(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(mtx_);
    auto it = recorderCallbacks_.find(instanceId);
    return it != recorderCallbacks_.end() ? it->second : nullptr;
}

void MediaClient::HandleRecorderError(const MessageParcel& msg,
                                      const std::shared_ptr<RecorderCallback>& cb)
{
    int32_t errorType = 0;
    int32_t errorCode = 0;
    std::string detail;
    if (DecodeRecorderError(msg.payload, errorType, errorCode, detail)) {
        // SR20260920851550：错误消息上报到达客户端的确认打点。
        REC_LOGI("onError delivered inst=%d type=%d code=%d detail=%s",
                   msg.instanceId, errorType, errorCode, detail.c_str());
        if (cb->onError != nullptr) {
            cb->onError(errorType, errorCode, detail);
        }
    } else {
        REC_LOGE("onError decode fail inst=%d", msg.instanceId);
    }
}

void MediaClient::HandleRecorderStateChange(const MessageParcel& msg,
                                            const std::shared_ptr<RecorderCallback>& cb)
{
    AVRecordingInfo info;
    if (DecodeAVRecordingInfo(msg.payload, info)) {
        // SR20260920851550：录制状态变化上报到达客户端的确认打点。
        REC_LOGI("onStateChange delivered inst=%d state=%d recMs=%lld",
                   msg.instanceId, static_cast<int32_t>(info.state),
                   static_cast<long long>(info.recordingTime));
        if (cb->onStateChange != nullptr) {
            cb->onStateChange(info);
        }
    } else {
        REC_LOGE("stateChange decode fail inst=%d", msg.instanceId);
    }
}

void MediaClient::HandleRecorderEventNotify(const MessageParcel& msg)
{
    // MSG_RECORDER_EVENT_NOTIFY=19: flag=0 carries a stateChange
    // (AVRecordingInfo payload), flag=1 carries an onError
    // (errorCode + detail payload), flag=2 carries an InstanceEvent
    // (background-management info, e.g. RECORDER_INFO_STOPPED_BY_MGR).
    if (msg.flag == 2) {
        DispatchNotifyEvent(msg);
        return;
    }
    // Global (instanceId==0) listener sees every instance's stateChange /
    // error event regardless of whether a per-instance callback exists.
    DispatchGlobalListener(msg);
    std::shared_ptr<RecorderCallback> cb = FindRecorderCallback(msg.instanceId);
    if (cb == nullptr) {
        // SR20260920851550 design 6.6: no per-instance listener registered,
        // event dropped silently — keep a trace point for diagnostics.
        REC_LOGI("no listener, drop event inst=%d flag=%d",
                   msg.instanceId, msg.flag);
        return;
    }
    if (msg.flag == 1) {
        HandleRecorderError(msg, cb);
        return;
    }
    HandleRecorderStateChange(msg, cb);
}

void MediaClient::OnReceive(const MessageParcel& msg)
{
    if (msg.msgId == MSG_RECORDER_EVENT_NOTIFY) {
        HandleRecorderEventNotify(msg);
        return;
    }
    std::lock_guard<std::mutex> lk(mtx_);
    pending_[msg.requestId] = msg;
    cv_.notify_all();
}

int32_t MediaClient::SendAndWait(int32_t msgId, int32_t instanceId, MessageParcel& resp,
                                 const std::vector<uint8_t>& payload)
{
    // Merged (SR20260920845999 + SR20260920846006): the recorder path keeps
    // the flag-aware fixed-timeout family, the extractor path uses
    // SendAndWaitPayload with an explicit timeout.
    return SendAndWaitWithPayload(msgId, instanceId, payload, resp);
}

int32_t MediaClient::SendAndWaitPayload(int32_t msgId, int32_t instanceId,
                                        const std::vector<uint8_t>& payload, MessageParcel& resp,
                                        int32_t timeoutMs)
{
    return SendAndWaitInternal(msgId, instanceId, payload, 0, resp, timeoutMs);
}

int32_t MediaClient::SendAndWaitWithPayload(int32_t msgId, int32_t instanceId,
                                            const std::vector<uint8_t>& payload, MessageParcel& resp)
{
    return SendAndWaitInternal(msgId, instanceId, payload, 0, resp, SEND_WAIT_TIMEOUT_MS);
}

int32_t MediaClient::SendAndWaitWithFlag(int32_t msgId, int32_t instanceId, int32_t flag,
                                         MessageParcel& resp)
{
    return SendAndWaitInternal(msgId, instanceId, {}, flag, resp, SEND_WAIT_TIMEOUT_MS);
}

int32_t MediaClient::SendAndWaitInternal(int32_t msgId, int32_t instanceId,
                                         const std::vector<uint8_t>& payload, int32_t flag,
                                         MessageParcel& resp, int32_t timeoutMs)
{
    if (messenger_ == nullptr) {
        MEDIA_LOGE("[MDK-0300] client no messenger");
        return MSERR_SERVICE_UNAVAILABLE;
    }
    MessageParcel req;
    req.msgId = msgId;
    req.requestId = nextRequestId_.fetch_add(1);
    req.instanceId = instanceId;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        req.senderUid = callerUid_;
    }
    req.payload = payload;
    req.flag = flag;
    req.callerTag = GetCallerTag();

    MEDIA_LOGI("[MDK-0304] client send, caller=%s msgId=%d req=%d inst=%d",
               MediaCallerTagName(req.callerTag), msgId, req.requestId, instanceId);
    int32_t ret = messenger_->Send(req);
    if (ret != MSERR_OK) {
        MEDIA_LOGE("[MDK-0305] client send fail, msgId=%d ret=%d", msgId, ret);
        return ret;
    }
    int32_t waitRet = WaitResponse(req, resp, timeoutMs);
    MEDIA_LOGI("[MDK-0306] client recv, req=%d ret=%d result=%d",
               req.requestId, waitRet, resp.result);
    return waitRet;
}

int32_t MediaClient::WaitResponse(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    return WaitIntraProc(req, resp, timeoutMs);
#else
    return WaitIpc(req, resp, timeoutMs);
#endif
}

#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
// Single-process: the client and daemon share an IntraProcMessengerPair. The
// client drains its own queue synchronously to receive the response.
// Single-process: the client and daemon share an IntraProcMessengerPair. The
// client drains its own queue synchronously to receive the response.
int32_t MediaClient::WaitIntraProc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    auto intra = std::static_pointer_cast<IntraProcMessenger>(messenger_);
    if (intra == nullptr) {
        MEDIA_LOGE("[MDK-0303] client unknown messenger type");
        return MSERR_IPC_FAIL;
    }
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(timeoutMs);
    // Pop the shared client queue in short slices so a waiter whose response
    // was stashed by another concurrent caller (pending_ map) still picks it
    // up instead of blocking until its own timeout (concurrent SendAndWait
    // used to steal/drop sibling responses).
    constexpr int32_t POP_SLICE_MS = 20;
    while (true) {
        {
            std::lock_guard<std::mutex> lk(mtx_);
            auto it = pending_.find(req.requestId);
            if (it != pending_.end()) {
                resp = it->second;
                pending_.erase(it);
                return resp.result;
            }
        }
        auto remain = deadline - std::chrono::steady_clock::now();
        if (remain <= std::chrono::steady_clock::duration::zero()) {
            MEDIA_LOGE("[MDK-0301] client wait timeout req=%d", req.requestId);
            return MSERR_IPC_FAIL;
        }
        int32_t sliceMs = static_cast<int32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(remain).count());
        if (sliceMs > POP_SLICE_MS) {
            sliceMs = POP_SLICE_MS;
        }
        MessageParcel tmp;
        if (!intra->WaitAndPop(tmp, sliceMs)) {
            continue; // slice elapsed: re-check pending_ and the deadline
        }
        if (tmp.msgId == MSG_RECORDER_EVENT_NOTIFY) {
            OnReceive(tmp); // dispatch to the recorder callback
            continue;
        }
        if (tmp.requestId == req.requestId) {
            resp = tmp;
            return resp.result;
        }
        // Sibling caller's response: stash it and let its owner pick it up.
        {
            std::lock_guard<std::mutex> lk(mtx_);
            pending_[tmp.requestId] = tmp;
            cv_.notify_all();
        }
    }
}

int32_t MediaClient::WaitIpc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    (void)req;
    (void)resp;
    (void)timeoutMs;
    MEDIA_LOGE("[MDK-0303] client unknown messenger type");
    return MSERR_IPC_FAIL;
}
#else
// Multi-process: the IpcMessenger reader thread fills pending_ and wakes cv_.
// Multi-process: the IpcMessenger reader thread fills pending_ and wakes cv_.
int32_t MediaClient::WaitIpc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    auto ipc = std::static_pointer_cast<IpcMessenger>(messenger_);
    if (ipc == nullptr) {
        MEDIA_LOGE("[MDK-0303] client unknown messenger type");
        return MSERR_IPC_FAIL;
    }
    std::unique_lock<std::mutex> lk(mtx_);
    bool ok = cv_.wait_for(lk, std::chrono::milliseconds(timeoutMs),
                           [this, &req] { return pending_.count(req.requestId) > 0; });
    if (!ok) {
        MEDIA_LOGE("[MDK-0301] client wait timeout req=%d", req.requestId);
        return MSERR_IPC_FAIL;
    }
    resp = pending_[req.requestId];
    pending_.erase(req.requestId);
    return resp.result;
}

int32_t MediaClient::WaitIntraProc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    (void)req;
    (void)resp;
    (void)timeoutMs;
    MEDIA_LOGE("[MDK-0303] client unknown messenger type");
    return MSERR_IPC_FAIL;
}
#endif

int32_t MediaClient::CreatePlayer(int32_t& outInstanceId)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, static_cast<int32_t>(InstanceType::AV_PLAYER), resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    MEDIA_LOGI("[MDK-0307] CreatePlayer ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
    return ret;
}

int32_t MediaClient::CreateRecorder(int32_t& outInstanceId)
{
    std::string ownerBundleName = GetTopAbilityBundleName();
    if (ownerBundleName.empty()) {
        MEDIA_LOGW("[REC-JOINT] MediaClient::CreateRecorder bundle empty");
    }
    MessageParcel resp;
    int32_t ret = SendAndWaitWithPayload(
        MSG_CREATE_INSTANCE,
        static_cast<int32_t>(InstanceType::AV_RECORDER),
        EncodeCreateInstancePayload(ownerBundleName, callerUid_),
        resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaClient::CreateRecorder ret=%d id=%d bundle=%s uid=%d",
        ret, (ret == MSERR_OK) ? outInstanceId : 0,
        ownerBundleName.c_str(), callerUid_);
    return ret;
}

int32_t MediaClient::CreateExtractor(int32_t& outInstanceId)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, static_cast<int32_t>(InstanceType::AV_EXTRACTOR), resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    MEDIA_LOGI("[MDK-0309] CreateExtractor ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
    return ret;
}

int32_t MediaClient::ReleaseInstance(int32_t instanceId)
{
    MessageParcel resp;
    return SendAndWait(MSG_RELEASE_INSTANCE, instanceId, resp);
}

int32_t MediaClient::GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo)
{
    // Payload layout: [u32 path length][path bytes], matching the daemon-side decoding.
    std::vector<uint8_t> payload;
    uint32_t pathLen = static_cast<uint32_t>(filePath.size());
    for (int i = 0; i < 4; ++i) {
        payload.push_back(static_cast<uint8_t>((pathLen >> (i * 8)) & 0xFF));
    }
    payload.insert(payload.end(), filePath.begin(), filePath.end());

    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_GET_MEDIA_INFO, instanceId, resp, payload);
    if (ret != MSERR_OK) {
        return ret;
    }
    // Response payload carries the MediaInfo encoded by SerializeMediaInfo.
    if (!DeserializeMediaInfo(resp.payload.data(), resp.payload.size(), outInfo)) {
        MEDIA_LOGE("[MDK-0302] decode media info fail reqId=%d", resp.requestId);
        return ERR_FILE_CORRUPTED;
    }
    return ERR_OK;
}

int32_t MediaClient::QueryInstance(int32_t instanceId, InstanceInfo& outInfo)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_QUERY_INSTANCE, instanceId, resp);
    MEDIA_LOGI("[MDK-0311] QueryInstance id=%d ret=%d", instanceId, ret);
    if (ret == MSERR_OK) {
        std::vector<InstanceInfo> infos;
        if (DecodeInstanceInfoList(resp.payload, infos) && !infos.empty()) {
            outInfo = infos.front();
        } else {
            outInfo.instanceId = resp.instanceId;
            outInfo.ownerUid = std::to_string(resp.senderUid);
            size_t pos = 0;
            int32_t type = 0;
            int32_t state = 0;
            int32_t bg = 0;
            if (ReadPayloadI32(resp.payload, pos, type) &&
                ReadPayloadI32(resp.payload, pos, state) &&
                ReadPayloadI32(resp.payload, pos, bg)) {
                outInfo.type = static_cast<InstanceType>(type);
                outInfo.state = state;
                outInfo.isBackground = (bg != 0);
            }
        }
    }
    return ret;
}

void MediaClient::DecodeLegacyInstanceList(const std::vector<uint8_t>& payload,
                                           std::vector<InstanceInfo>& outInfos)
{
    // Legacy (pre-SR20260920845999) wire-format fallback: plain i32 fields.
    outInfos.clear();
    size_t pos = 0;
    int32_t count = 0;
    if (!ReadPayloadI32(payload, pos, count)) {
        return;
    }
    outInfos.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; i++) {
        InstanceInfo info;
        int32_t type = 0;
        int32_t state = 0;
        int32_t bg = 0;
        if (!ReadPayloadI32(payload, pos, info.instanceId) ||
            !ReadPayloadI32(payload, pos, type) ||
            !ReadPayloadI32(payload, pos, state) ||
            !ReadPayloadI32(payload, pos, bg)) {
            break;
        }
        info.type = static_cast<InstanceType>(type);
        info.state = state;
        info.isBackground = (bg != 0);
        ReadPayloadStr(payload, pos, info.ownerUid);
        outInfos.push_back(std::move(info));
    }
}

int32_t MediaClient::QueryAllInstances(std::vector<InstanceInfo>& outInfos)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_QUERY_ALL, 0, resp);
    MEDIA_LOGI("[MDK-0312] QueryAllInstances ret=%d", ret);
    if (ret == MSERR_OK && !DecodeInstanceInfoList(resp.payload, outInfos)) {
        DecodeLegacyInstanceList(resp.payload, outInfos);
    }
    return ret;
}

int32_t MediaClient::SetAudioProfile(int32_t instanceId, AudioCaptureSourceType type)
{
    MessageParcel resp;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_AUDIO_PROFILE, instanceId,
                                  EncodeAudioProfile(type), resp);
}

int32_t MediaClient::SetVideoProfile(int32_t instanceId, VideoCaptureSourceType type,
                                     const VideoCaptureProfile& profile)
{
    MessageParcel resp;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_VIDEO_PROFILE, instanceId,
                                  EncodeVideoProfile(type, profile), resp);
}

int32_t MediaClient::SetMediaInfo(int32_t instanceId, const std::vector<AVMetadataItem>& info)
{
    MessageParcel resp;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_MEDIA_INFO, instanceId,
                                  EncodeMediaInfo(info), resp);
}

int32_t MediaClient::SetFileOutputProfile(int32_t instanceId, const AVFileOutputProfile& profile)
{
    MessageParcel resp;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_FILE_OUTPUT, instanceId,
                                  EncodeAVFileOutputProfile(profile), resp);
}

int32_t MediaClient::PrepareRecorder(int32_t instanceId)
{
    MessageParcel resp;
    return SendAndWait(MSG_RECORDER_PREPARE, instanceId, resp);
}

std::string MediaClient::GetRecorderSurface(int32_t instanceId)
{
    MEDIA_LOGI("[MDK-0321] get recorder surface send begin id=%d", instanceId);
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_RECORDER_GET_SURFACE, instanceId, resp);
    if (ret != MSERR_OK || resp.result != MSERR_OK) {
        // 定位要点：ret!=0 为客户端发送/等待失败（如 [MDK-0301] 2s 超时）；
        // ret==0 但 resp.result!=0 为 daemon 侧 GetSurface 返回失败（如 -105）。
        MEDIA_LOGE("[MDK-0322] get recorder surface fail id=%d ret=%d daemonResult=%d",
                   instanceId, ret, resp.result);
        return std::string();
    }
    std::string surfaceInfo;
    if (!DecodeSurfaceInfo(resp.payload, surfaceInfo)) {
        MEDIA_LOGE("[MDK-0323] get recorder surface decode fail id=%d payloadLen=%zu",
                   instanceId, resp.payload.size());
        return std::string();
    }
    MEDIA_LOGI("[MDK-0324] get recorder surface ok id=%d info=%s",
               instanceId, surfaceInfo.c_str());
    return surfaceInfo;
}

int32_t MediaClient::StartRecorder(int32_t instanceId)
{
    MessageParcel resp;
    return SendAndWait(MSG_RECORDER_START, instanceId, resp);
}

int32_t MediaClient::StopRecorder(int32_t instanceId)
{
    // SR20260920846170: manual stop is always block/flush (design 3.6) —
    // no block flag on the message; the daemon-side engine stop always waits
    // for the SampleQueue drain and the muxer trailer.
    MessageParcel resp;
    return SendAndWait(MSG_RECORDER_STOP, instanceId, resp);
}

int32_t MediaClient::ResetRecorder(int32_t instanceId)
{
    MessageParcel resp;
    return SendAndWait(MSG_RECORDER_RESET, instanceId, resp);
}

int32_t MediaClient::QueryRecordingInfo(int32_t instanceId, AVRecordingInfo& outInfo)
{
    return RecorderGetRecordingInfo(instanceId, outInfo);
}

int32_t MediaClient::SetRecorderCallback(int32_t instanceId, const std::shared_ptr<RecorderCallback>& cb)
{
    if (cb == nullptr) {
        return MSERR_INVALID_VAL;
    }
    {
        // The callback object stays client-side; it never crosses the message
        // boundary as a raw pointer (design 2026-11-19 baseline). Events are
        // received through MSG_RECORDER_EVENT_NOTIFY=19.
        std::lock_guard<std::mutex> lk(mtx_);
        recorderCallbacks_[instanceId] = cb;
    }
    MessageParcel resp;
    return SendAndWaitWithPayload(MSG_REGISTER_EVENT, instanceId, {}, resp);
}

int32_t MediaClient::GetActiveRecorder(int32_t& outInstanceId)
{
    std::vector<InstanceInfo> infos;
    int32_t ret = QueryAllInstances(infos);
    if (ret != MSERR_OK) {
        return ret;
    }
    int32_t found = 0;
    for (const auto& info : infos) {
        if (info.type == InstanceType::AV_RECORDER) {
            found = info.instanceId;
            if (info.state == static_cast<int32_t>(InstanceState::RUN)) {
                break;
            }
        }
    }
    if (found == 0) {
        return MSERR_INSTANCE_NOT_FOUND;
    }
    outInstanceId = found;
    return MSERR_OK;
}

// SR20260920851362: background-management query. Reuses MSG_QUERY_ALL=4 with
// flag=1 so the server returns the recorder view (AVRecordingInfo list) while
// the existing flag=0 path keeps returning InstanceInfo entries.
int32_t MediaClient::QueryAllRecorderLite(std::vector<AVRecordingInfo>& outInfos)
{
    MessageParcel resp;
    int32_t ret = SendAndWaitWithFlag(MSG_QUERY_ALL, 0, 1, resp);
    REC_LOGI("QueryAllRecorderLite ret=%d", ret);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (!DecodeAVRecordingInfoList(resp.payload, outInfos)) {
        outInfos.clear();
        return MSERR_INVALID_VAL;
    }
    return MSERR_OK;
}

// Remote force stop: flag=1 tells the daemon to route to
// MediaService::StopRecorderInstance (permission check + notify + erase)
// instead of the ordinary instance StopRecorder path.
int32_t MediaClient::StopRecorderLite(int32_t instanceId)
{
    MessageParcel resp;
    return SendAndWaitWithFlag(MSG_RECORDER_STOP, instanceId, 1, resp);
}

int32_t MediaClient::GetActiveRecorderLite(int32_t& outInstanceId)
{
    std::vector<AVRecordingInfo> all;
    int32_t ret = QueryAllRecorderLite(all);
    if (ret != MSERR_OK) {
        return ret;
    }
    if (all.empty()) {
        return MSERR_INSTANCE_NOT_FOUND;
    }
    outInstanceId = all.front().instanceId;
    return MSERR_OK;
}

int32_t MediaClient::RegisterEventListener(int32_t instanceId, const EventListener& listener)
{
    size_t listeners = 0;
    {
        std::lock_guard<std::mutex> lk(listenerMtx_);
        eventListeners_[instanceId] = listener;
        listeners = eventListeners_.size();
    }
    // Send the registration outside listenerMtx_: the wait path must never
    // hold the listener lock while a notify callback may be dispatched.
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_REGISTER_EVENT, instanceId, resp);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaClient::RegisterEventListener inst=%d listeners=%d ret=%d",
        instanceId, static_cast<int>(listeners), ret);
    return ret;
}

int32_t MediaClient::UnregisterEventListener(int32_t instanceId)
{
    size_t listeners = 0;
    {
        std::lock_guard<std::mutex> lk(listenerMtx_);
        eventListeners_.erase(instanceId);
        listeners = eventListeners_.size();
    }
    MessageParcel resp;
    int32_t ret = SendAndWaitWithFlag(MSG_REGISTER_EVENT, instanceId, 1, resp);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaClient::UnregisterEventListener inst=%d listeners=%d ret=%d",
        instanceId, static_cast<int>(listeners), ret);
    return ret;
}

int32_t MediaClient::GetRecordingInfo(std::vector<RecordingInfo>& outInfos)
{
    HAL_UartDebugPrintf("[REC-T] query-client-begin ts=%llu",
        static_cast<unsigned long long>(TraceNowMs()));
    MessageParcel resp;
    HAL_UartDebugPrintf("[REC-T] query-client-send ts=%llu",
        static_cast<unsigned long long>(TraceNowMs()));
    int32_t ret = SendAndWait(MSG_RECORDER_GET_RECORDING_INFO_REQ, 0, resp);
    if (ret != MSERR_OK) {
        outInfos.clear();
        HAL_UartDebugPrintf(
            "[REC-JOINT] MediaClient::GetRecordingInfo ret=%d count=0", ret);
        return ret;
    }
    if (!DecodeRecordingInfoList(resp.payload, outInfos)) {
        outInfos.clear();
        HAL_UartDebugPrintf(
            "[REC-JOINT] MediaClient::GetRecordingInfo decode fail");
        return MSERR_INVALID_VAL;
    }
    HAL_UartDebugPrintf("[REC-JOINT] MediaClient::GetRecordingInfo ret=%d count=%d",
        ret, static_cast<int>(outInfos.size()));
    for (const auto& info : outInfos) {
        HAL_UartDebugPrintf(
            "[REC-JOINT] MediaClient::GetRecordingInfo item id=%d state=%d bundle=%s",
            info.instanceId, static_cast<int>(info.state), info.ownerBundleName.c_str());
    }
    HAL_UartDebugPrintf("[REC-T] query-client-end ret=0 ts=%llu",
        static_cast<unsigned long long>(TraceNowMs()));
    return MSERR_OK;
}

void MediaClient::DispatchGlobalListener(const MessageParcel& msg)
{
    // Fast path: no global (instanceId==0) listener -> drop early, skip decode/log.
    EventListener cb;
    size_t listeners = 0;
    {
        std::lock_guard<std::mutex> lk(listenerMtx_);
        listeners = eventListeners_.size();
        auto it = eventListeners_.find(0);
        if (it == eventListeners_.end()) {
            HAL_UartDebugPrintf(
                "[REC-JOINT] MediaClient::DispatchGlobalListener inst=%d no-listener",
                msg.instanceId);
            return;
        }
        cb = it->second;
    }
    InstanceEvent ev;
    ev.instanceId = msg.instanceId;
    if (msg.flag == 1) {
        int32_t errorType = 0;
        int32_t errorCode = 0;
        std::string detail;
        if (!DecodeRecorderError(msg.payload, errorType, errorCode, detail)) {
            return;
        }
        (void)errorType;
        ev.type = "error";
        ev.code = errorCode;
        ev.extra = detail;
    } else {
        AVRecordingInfo info;
        if (!DecodeAVRecordingInfo(msg.payload, info)) {
            return;
        }
        ev.type = "stateChange";
        ev.code = static_cast<int32_t>(info.state);
    }
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaClient::DispatchGlobalListener inst=%d type=%s code=%d listeners=%d",
        ev.instanceId, ev.type.c_str(), ev.code, static_cast<int>(listeners));
    HAL_UartDebugPrintf("[REC-T] evt-client inst=%d code=%d ts=%llu",
        ev.instanceId, ev.code, static_cast<unsigned long long>(TraceNowMs()));
    cb(ev); // application callback runs outside the lock
}

void MediaClient::DispatchNotifyEvent(const MessageParcel& msg)
{
    InstanceEvent ev;
    if (!DecodeInstanceEvent(msg.payload, ev)) {
        return;
    }
    EventListener cb;
    {
        std::lock_guard<std::mutex> lk(listenerMtx_);
        auto it = eventListeners_.find(ev.instanceId);
        if (it != eventListeners_.end()) {
            cb = it->second;
        }
    }
    if (cb == nullptr) {
        // SR20260920851550 design 6.6: dedicated event (flag=2) with no
        // registered per-instance listener — dropped, keep a trace point.
        MEDIA_LOGI("[MDK-0320] no listener, drop event inst=%d type=%s",
                   ev.instanceId, ev.type.c_str());
        return;
    }
    cb(ev); // application callback runs outside the lock
}

int32_t MediaClient::SetAudioSource(int32_t instanceId, AudioCaptureSourceType source)
{
    return SetAudioProfile(instanceId, source);
}

int32_t MediaClient::SetVideoSource(int32_t instanceId, VideoCaptureSourceType source)
{
    MessageParcel resp;
    VideoCaptureProfile profile;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_VIDEO_PROFILE, instanceId,
                                  EncodeVideoProfile(source, profile), resp);
}

int32_t MediaClient::SetVideoProfile(int32_t instanceId, const VideoCaptureProfile& profile)
{
    VideoCaptureSourceType type = VIDEO_CAPTRUE_SOURCE_YUV;
    {
        InstanceInfo info;
        if (QueryInstance(instanceId, info) == MSERR_OK) {
            type = VIDEO_CAPTRUE_SOURCE_YUV;
        }
    }
    return SetVideoProfile(instanceId, type, profile);
}

int32_t MediaClient::SetFileFormat(int32_t instanceId, MediaFileFormat format)
{
    MessageParcel resp;
    AVFileOutputProfile profile;
    profile.outputFormat = format;
    return SendAndWaitWithPayload(MSG_RECORDER_SET_FILE_OUTPUT, instanceId,
                                  EncodeAVFileOutputProfile(profile), resp);
}

int32_t MediaClient::RecorderPrepare(int32_t instanceId)
{
    return PrepareRecorder(instanceId);
}

int32_t MediaClient::RecorderGetInputSurface(int32_t instanceId, std::shared_ptr<Surface>& outSurface)
{
    std::string surfaceInfo = GetRecorderSurface(instanceId);
    uint64_t id = 0;
    if (!ParseSurfaceId(surfaceInfo, id)) {
        MEDIA_LOGE("[MDK-0325] parse surface id fail id=%d len=%zu",
                   instanceId, surfaceInfo.size());
        return MSERR_RECORDER_GET_SURFACE_FAIL;
    }
    MEDIA_LOGI("[MDK-0326] recorder get input surface ok id=%d surfaceId=%llu",
               instanceId, static_cast<unsigned long long>(id));
    outSurface = std::make_shared<Surface>(id);
    return MSERR_OK;
}

int32_t MediaClient::RecorderGetSurface(int32_t instanceId, std::shared_ptr<Surface>& outSurface)
{
    return RecorderGetInputSurface(instanceId, outSurface);
}

int32_t MediaClient::RecorderStart(int32_t instanceId)
{
    return StartRecorder(instanceId);
}

int32_t MediaClient::RecorderStop(int32_t instanceId)
{
    return StopRecorder(instanceId);
}

int32_t MediaClient::RecorderReset(int32_t instanceId)
{
    return ResetRecorder(instanceId);
}

int32_t MediaClient::CheckQueryThrottle(int32_t instanceId)
{
    std::lock_guard<std::mutex> lk(mtx_);
    auto now = std::chrono::steady_clock::now();
    auto it = lastQueryTsMap_.find(instanceId);
    if (it != lastQueryTsMap_.end()) {
        auto delta = std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second).count();
        if (delta < QUERY_THROTTLE_MS) {
            return MSERR_INVALID_VAL;
        }
    }
    lastQueryTsMap_[instanceId] = now;
    return MSERR_OK;
}

int32_t MediaClient::RecorderGetRecordingInfo(int32_t instanceId, AVRecordingInfo& outInfo)
{
    int32_t ret = CheckQueryThrottle(instanceId);
    if (ret != MSERR_OK) {
        MEDIA_LOGW("[MDK-0310] query throttled id=%d", instanceId);
        return ret;
    }
    MessageParcel resp;
    ret = SendAndWait(MSG_RECORDER_GET_RECORDING_INFO, instanceId, resp);
    if (ret == MSERR_OK && !DecodeAVRecordingInfo(resp.payload, outInfo)) {
        return MSERR_INVALID_VAL;
    }
    return ret;
}

int32_t MediaClient::InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode)
{
    std::vector<uint8_t> payload;
    auto appendI32 = [&payload](int32_t v) {
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
        payload.insert(payload.end(), p, p + sizeof(v));
    };
    appendI32(static_cast<int32_t>(filePath.size()));
    payload.insert(payload.end(), filePath.begin(), filePath.end());
    appendI32(static_cast<int32_t>(mode));
    MessageParcel resp;
    int32_t ret = SendAndWaitPayload(MSG_EXTRACTOR_INIT, instanceId, payload, resp);
    MEDIA_LOGI("[MDK-0313] InitExtractor id=%d ret=%d", instanceId, ret);
    return ret == MSERR_OK ? resp.result : ret;
}

// Deserialized thumbnail frame fields shared by the frame builders.
struct ThumbnailFrameDesc {
    int32_t width;
    int32_t height;
    int32_t stride;
    int32_t uvOffset;
    int64_t virAddr;
    int64_t phyAddr;
};

// Fills the NV12 GraphicFrame descriptor from the deserialized thumbnail fields.
static GraphicFrame BuildThumbnailFrame(const ThumbnailFrameDesc& desc)
{
    GraphicFrame frame = GraphicFrame();
    frame.format = GRAPHIC_FRAME_FORMAT_NV12;
    frame.width = static_cast<uint32_t>(desc.width);
    frame.height = static_cast<uint32_t>(desc.height);
    frame.chunkCount = 1;
    frame.chunks[0].virAddr = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(desc.virAddr));
    frame.chunks[0].phyAddr = static_cast<uint64_t>(static_cast<uintptr_t>(desc.phyAddr));
    frame.chunks[0].stride = static_cast<uint32_t>(desc.stride);
    // Y (stride*height) + UV (stride*height/2); the UV plane starts at uvOffset.
    frame.chunks[0].size = static_cast<uint32_t>(desc.uvOffset) +
        static_cast<uint32_t>(desc.stride) * ((static_cast<uint32_t>(desc.height) + 1) / 2);
    frame.context = nullptr;
    return frame;
}

static SurfaceBuffer* BuildThumbnailSurfaceBuffer(const ThumbnailFrameDesc& desc, int32_t& err)
{
    err = MSERR_NO_MEMORY;
    SurfaceBuffer* surfaceBuffer = SurfaceBuffer::CreateSurfaceBuffer(nullptr);
    if (surfaceBuffer == nullptr) {
        MEDIA_LOGE("[MDK-0314] create surface buffer fail");
        return nullptr;
    }
    GraphicFrame frame = BuildThumbnailFrame(desc);
    if (surfaceBuffer->SetFrame(frame) != 0) {
        (void)SurfaceBuffer::DestroySurfaceBuffer(surfaceBuffer);
        MEDIA_LOGE("[MDK-0314] set frame fail");
        err = MSERR_INVALID_PARAM;
        return nullptr;
    }
    err = MSERR_OK;
    return surfaceBuffer;
}

int32_t MediaClient::ExtractThumbnail(int32_t instanceId, int64_t timePointMs,
                                      SurfaceBuffer*& outSurfaceBuffer)
{
    outSurfaceBuffer = nullptr;
    std::vector<uint8_t> payload;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&timePointMs);
    payload.insert(payload.end(), p, p + sizeof(timePointMs));
    MessageParcel resp;
    int32_t ret = SendAndWaitPayload(MSG_EXTRACT_THUMBNAIL, instanceId, payload, resp,
                                      EXTRACT_WAIT_TIMEOUT_MS);
    MEDIA_LOGI("[MDK-0314] ExtractThumbnail id=%d ret=%d", instanceId, ret);
    if (ret != MSERR_OK || resp.result != MSERR_OK) {
        return ret == MSERR_OK ? resp.result : ret;
    }
    size_t pos = 0;
    ThumbnailFrameDesc desc {};
    int32_t mode = 0;
    if (!ReadPayloadI32(resp.payload, pos, desc.width) || !ReadPayloadI32(resp.payload, pos, desc.height) ||
        !ReadPayloadI32(resp.payload, pos, desc.stride) || !ReadPayloadI32(resp.payload, pos, mode) ||
        !ReadPayloadI32(resp.payload, pos, desc.uvOffset) ||
        !ReadPayloadI64(resp.payload, pos, desc.virAddr) || !ReadPayloadI64(resp.payload, pos, desc.phyAddr)) {
        return MSERR_IPC_FAIL;
    }
    // The mode field is kept only for serialization compatibility; the format is fixed NV12.
    (void)mode;
    int32_t err = MSERR_OK;
    outSurfaceBuffer = BuildThumbnailSurfaceBuffer(desc, err);
    return err;
}

} // namespace Media
} // namespace OHOS
