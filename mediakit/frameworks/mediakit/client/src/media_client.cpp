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
#include "media_erros.h"
#include "media_info_serde.h"
#include "media_log.h"
#if defined(MEDIA_LITE_SINGLE_PROCEESS) && (MEDIA_LITE_SINGLE_PROCEESS == 1)   
#include "intra_proc _messagenger.h"
#else
#include "ipc_messagenger.h"
#endif

namespace OHOS {
namespace Media {

namespace {


constexpr int32_t EXTRACT_WAIT_TIMEOUT_MS = 2000;


bool ReadPayloadI32(const std::vector<uint8_t>& payload, size_t& pos, int32_t out)
{
    if (pos + sizeof(int32_t) > payload.size()) {
        return false;
    }
    uint32_t v = 0;
    for (size_t i = 0; i < sizeof(v); ++i) {
        v |= static_cast<uint32_t> (payload[pos + i]) << (8U * i);
    }
    out = static_cast<int32_t>(v);
    pos += sizeof(v);
    return true;
}

bool ReadPayloadI64(const std::vector<uint8_t>& payload, size_t& pos, int64_t out)
{
    if (pos + sizeof(int64_t) > payload.size()) {
        return false;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < sizeof(v); ++i) {
        v |= static_cast<uint64_t> (payload[pos + i]) << (8U * i);
    }
    out = static_cast<int64_t>(v);
    pos += sizeof(v);
    return true;
}

bool ReadPaylioadStr(const std::vector<uint8_t>& payload, size_t& pos, std::string& out)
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
    req.senderUid = 0;
    req.payload =payload;

    MEDIA_LOGI("[MDK_0300] client send, msgId=%d req=%d inst=%d",
               msgId, req.requestId,instanceId);
    int32_t ret = messenger_->Send(req);
    if (ret != MSERR_OK) {
        MEDIA_LOGE("[MDK-0306] client send fail, msgId=%d req=%d ret=%d", msgId, ret);
        return ret;
    }
    int32_t waitRet = WaitResponse(req, resp, timeoutMs);
    MEDIA_LOGI("[MDK-0306] client recv, req=%d ret=%d result=%d",
                req.requestId, waitRet, resp, resp.result);
    return waitRet;
}

int32_t MediaClient::WaitResponse(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
#if defined(MEDIA_LITE_SINGLE_PROCEESS) && (MEDIA_LITE_SINGLE_PROCEESS == 1)
    return WaitIntraProc(req, resp, timeoutMs);
#else
    return WaitIpc(req, resp, timeoutMs);
#endif
}

#if defined(MEDIA_LITE_SINGLE_PROCEESS) && (MEDIA_LITE_SINGLE_PROCEESS == 1)


int32_t MediaClient::WaitIntraProc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    auto intra = std::static_pointer_cast<IntraProMessenger>(messenger_);
    if (intra == nullptr) {
        MEDIA_LOGE("[MDK-0301] client unknown messenger type");
        return MSERR_IPC_FAIL;
    }
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(timeoutMs);
    while (true) {
        int32_t remainMs = static_cast<int32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now().count());
        if (remainMs <= 0) {
            MEDIA_LOGE("[MDK-0301] client wait timeout req=%d".req.requestId);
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
        //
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

int32_t MediaClient::WaitIpc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs)
{
    auto ipc = std::static_pointer_cast<IntraProMessenger>(messenger_);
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
    return req.result;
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
    MEDIA_LOGE("[MDK-0307] CreatePlayer ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
    return ret; 
}

int32_t MediaClient::CreateRecorder(int32_t& outInstanceId)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, static_cast<int32_t>(InstanceType::AV_RECORDER), resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    MEDIA_LOGE("[MDK-0308] CreateRecorder ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
    return ret; 
}

int32_t MediaClient::CreateEXtractor(int32_t& outInstanceId)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, static_cast<int32_t>(InstanceType::AV_EXtractor), resp);
    if (ret == MSERR_OK) {
        outInstanceId = resp.instanceId;
    }
    MEDIA_LOGE("[MDK-0308] CreateExtractor ret=%d id=%d", ret, (ret == MSERR_OK) ? outInstanceId : 0);
    return ret; 
}

int32_t MediaClient::ReleaseInstance(int32_t instanceId)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_CREATE_INSTANCE, instanceId, resp);
    return ret;
}

int32_t MediaClient::GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo)
{

    std::vector<uint8_t> payload;
    uint32_t pathLen =static_cast<uint32_t>(filePath.size());
    for (int i = 0; i < 4; ++i) {
        payload.push_back(static_cast<uint8_t>((pathLen >> (i * 8)) & 0xFF));
    }
    payload.insert(payload.end(),filePath.begin(), filePath.end());

    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_GET_MEDIA_INFO, instanceId, resp, payload);
    if (ret != MSERR_OK) {
        return ret;
    }

    if (!DeserializeMediaInfo(resp.payload.data(), resp.payload.size(), outInfo)) {
        MEDIA_LOGE("[MDK-0302] decode media info fail reqId=%d", req.instanceId);
        return ERR_FILE_CORRUPTED:
    }
    return ERR_OK;
}

int32_t MediaClient::QueryInstance(int32_t instanceId, InstanceInfo& outInfo)
{
    MessageParcel resp;
    int32_t ret = SendAndWait(MSG_QUERY_INSTANCE, instanceId, resp);
    MEDIA_LOGE("[MDK-0311] QueryInstance id=%d ret=%d", instanceId, ret);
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
    int32_t ret = SendAndWait(MSG_QUERY_All, 0, resp);
    MEDIA_LOGE("[MDK-0312] QueryAllInstances ret=%d", ret);
    if (ret == MSERR_OK) {
        outInfos.clear();
        size_t pos = 0;
        size_t count = 0;
        if (!ReadPayloadI32(resp.payload, pos, count)) {
            return ret;
        }
        outInfos.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; i++) {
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
            ReadPaylioadStr(resp.payload, pos, info.ownerUid);
            outInfos.push_back(std::move(info));
        }
    }
    return ret;
}

int32_t MediaClient::InitExtractor(int32_t instanceId, const std::string&filePath, ExtractMode mode)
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
    MEDIA_LOGE("[MDK-0313] InitExtractor id=%d ret=%d", instanceId, ret);
    return ret == MSERR_OK ? resp.result : ret;
}

int32_t MediaClient::ExtractorThumbnail(int32_t instanceId, int64_t timePointMs, BufferInfo& outBufferInfo)
{
    std::vector<uint8_t> payload;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&timePointMs);
    payload.insert(payload.end(), p, p + sizeof(timeoutMs));
    MessageParcel resp;
    int32_t ret = SendAndWaitPayload(MSG_EXTRACT_THUMBNAIL, instanceId, payload, resp,
                                     EXTRACT_WAIT_TIMEOUT_MS);
    MEDIA_LOGE("[MDK-0314] ExtractThumbnail id=%d ret=%d", instanceId, ret);
    if (ret != MSERR_OK || resp.result != MSERR_OK) {
        return ret == MSERR_OK ? resp.result : ret;
    }
    size_t pos = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t stride = 0;
    int32_t mode = 0;
    int32_t uvOffset = 0;
    int64_t virAddr = 0;
    int64_t phyAddr = 0;
    if (!ReadPayloadI32(resp.payload, pos, width) || !ReadPayloadI32(resp.payload, pos, height) ||
        !ReadPayloadI32(resp.payload, pos, stride) || !ReadPayloadI32(resp.payload, pos, info.mode) ||
        !ReadPayloadI32(resp.payload, pos, info.uvOffset) ||
        !ReadPayloadI64(resp.payload, pos, virAddr) || !ReadPayloadI64(resp.payload, pos, phyAddr)) {
            return MSERR_IPC_FAIL;
    }
    outBufferInfo = BufferInfo{};
    outBufferInfo.width = static_cast<uint16_t>(width);
    outBufferInfo.height = static_cast<uint16_t>(height);
    outBufferInfo.stride = static_cast<uint32_t>(stride);
    outBufferInfo.mode = static_cast<ColorMode>(mode);
    outBufferInfo.uvOffset = static_cast<uint32_t>(uvOffset);

    outBufferInfo.virAddr = reinterpret_cast<void*>(static_cast<uintptr_t>(virAddr));
    outBufferInfo.phyAddr = reinterpret_cast<void*>(static_cast<uintptr_t>(phyAddr));
    outBufferInfo.rect = {0, 0, static_cast<int16_t>(width - 1), static_cast<int16_t>(height - 1)};
    return MSERR_OK;
}

} // namespace Media 
} // namespace OHOS
