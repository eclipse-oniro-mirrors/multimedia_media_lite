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
#include <thread>
#include "media_errors.h"
#include "media_info_serde.h"
#include "media_log.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
#include "intra_proc_messenger.h"
#else
#include "ipc_messenger.h"
#endif

namespace OHOS {
namespace Media {

namespace {
constexpr int32_t EXTRACT_WAIT_TIMEOUT_MS = 2000;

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

void MediaClient::OnReceive(const MessageParcel& msg)
{
    std::lock_guard<std::mutex> lk(mtx_);
    pending_[msg.requestId] = msg;
    cv_.notify_all();
}

int32_t MediaClient::SendAndWait(int32_t msgId, int32_t instanceId, MessageParcel& resp,
                                 const std::vector<uint8_t>& payload)
{
    return SendAndWaitPayload(msgId, instanceId, payload, resp);
}

int32_t MediaClient::SendAndWaitPayload(int32_t msgId, int32_t instanceId,
                                        const std::vector<uint8_t>& payload, MessageParcel& resp,
                                        int32_t timeoutMs)
{
    if (messenger_ == nullptr) {
        MEDIA_LOGE("[MDK-0300] client no messenger");
        return MSERR_SERVICE_UNAVAILABLE;
    }
    MessageParcel req;
    req.msgId = msgId;
    req.requestId = nextRequestId_.fetch_add(1);
    req.instanceId = instanceId;
    req.senderUid = 0; // populated by caller context in production
    req.payload = payload; // Optional request payload (e.g. file path for MSG_GET_MEDIA_INFO)

    MEDIA_LOGI("[MDK-0304] client send, msgId=%d req=%d inst=%d",
               msgId, req.requestId, instanceId);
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
// Single-process mode.
int32_t MediaClient::WaitIntraProc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    auto intra = std::static_pointer_cast<IntraProcMessenger>(messenger_);
    if (intra == nullptr) {
        MEDIA_LOGE("[MDK-0303] client unknown messenger type");
        return MSERR_IPC_FAIL;
    }
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(timeoutMs);
    while (true) {
        int32_t remainMs = static_cast<int32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()).count());
        if (remainMs <= 0) {
            MEDIA_LOGE("[MDK-0301] client wait timeout req=%d", req.requestId);
            return MSERR_IPC_FAIL;
        }
        MessageParcel tmp;
        if (!intra->WaitAndPop(tmp, remainMs)) {
            MEDIA_LOGE("[MDK-0301] client wait timeout req=%d", req.requestId);
            return MSERR_IPC_FAIL;
        }
        if (tmp.requestId == req.requestId) {
            resp = tmp;
            return resp.result;
        }
        // Not our response: deliver to listener if it's a notification.
        OnReceive(tmp);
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
// Multi-process mode.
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
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, static_cast<int32_t>(InstanceType::AV_RECORDER), resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    MEDIA_LOGI("[MDK-0308] CreateRecorder ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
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
    int32_t ret = SendAndWait(MSG_RELEASE_INSTANCE, instanceId, resp);
    return ret;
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
    return ret;
}

int32_t MediaClient::QueryAllInstances(std::vector<InstanceInfo>& outInfos)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_QUERY_ALL, 0, resp);
    MEDIA_LOGI("[MDK-0312] QueryAllInstances ret=%d", ret);
    if (ret == MSERR_OK) {
        outInfos.clear();
        size_t pos = 0;
        int32_t count = 0;
        if (!ReadPayloadI32(resp.payload, pos, count)) {
            return ret;
        }
        outInfos.reserve(static_cast<size_t>(count));
        for (int32_t i = 0; i < count; i++) {
            InstanceInfo info;
            int32_t type = 0;
            int32_t state = 0;
            int32_t bg = 0;
            if (!ReadPayloadI32(resp.payload, pos, info.instanceId) ||
                !ReadPayloadI32(resp.payload, pos, type) ||
                !ReadPayloadI32(resp.payload, pos, state) ||
                !ReadPayloadI32(resp.payload, pos, bg)) {
                break;
            }
            info.type = static_cast<InstanceType>(type);
            info.state = state;
            info.isBackground = (bg != 0);
            ReadPayloadStr(resp.payload, pos, info.ownerUid);
            outInfos.push_back(std::move(info));
        }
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
