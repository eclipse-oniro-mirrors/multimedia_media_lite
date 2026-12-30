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

#include "media_daemon.h"
#include "media_info_serde.h"
#include "av_extractor_instance.h"
#include "hal_uart_api.h"
#include <cstdio>
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"
#include "media_errors.h"
#include "media_log.h"
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
#include "intra_proc_messenger.h"
#else
#include "ipc_messenger.h"
#endif

namespace OHOS {
namespace Media {

namespace {
constexpr const char* DAEMON_THREAD_NAME = "Media_Daemon";
constexpr size_t DAEMON_STACK_SIZE = 32 * 1024; // daemon thread stack size

void AppendI32(MessageParcel& resp, int32_t v)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    resp.payload.insert(resp.payload.end(), p, p + sizeof(v));
}

void AppendStr(MessageParcel& resp, const std::string& s)
{
    AppendI32(resp, static_cast<int32_t>(s.size()));
    resp.payload.insert(resp.payload.end(), s.begin(), s.end());
}

void AppendI64(MessageParcel& resp, int64_t v)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
    resp.payload.insert(resp.payload.end(), p, p + sizeof(v));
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
} // namespace

MediaDaemon::MediaDaemon()
{
    SetName(DAEMON_THREAD_NAME);
    SetStackSize(DAEMON_STACK_SIZE);
    loop_.SetHandler([this](const MessageParcel& m) { HandleMessage(m); });
}

MediaDaemon::~MediaDaemon()
{
    Stop();
}

MediaDaemon& MediaDaemon::GetInstance()
{
    static MediaDaemon inst;
    return inst;
}

void MediaDaemon::SetMessenger(std::shared_ptr<IMessageTransceiver> messenger)
{
    messenger_ = std::move(messenger);
    if (messenger_ != nullptr) {
        messenger_->SetReceiver(this);
    }
}

std::shared_ptr<IMessageTransceiver> MediaDaemon::GetMessenger() const
{
    return messenger_;
}

int32_t MediaDaemon::Start()
{
    if (started_.exchange(true)) {
        return MSERR_ALREADY_EXISTS;
    }
    MEDIA_LOGI("[MDK-0001] daemon starting, singleProc=%d", MEDIA_LITE_SINGLE_PROCESS);

    if (messenger_ == nullptr) {
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
        MEDIA_LOGW("[MDK-0001a] daemon: no messenger injected");
#else
        auto ipc = std::make_shared<IpcMessenger>();
        messenger_ = ipc;
        messenger_->SetReceiver(this);
#endif
    }

    int32_t ret = MediaThread::Start();
    if (ret != MSERR_OK) {
        MEDIA_LOGE("[MDK-0002] daemon thread start fail ret=%d", ret);
        started_ = false;
        return ret;
    }
    return MSERR_OK;
}

int32_t MediaDaemon::Stop()
{
    if (!started_.exchange(false)) {
        return MSERR_OK;
    }
    loop_.Stop();
    // Wake any IntraProcMessenger WaitAndPop so the daemon thread can exit.
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    auto intra = std::static_pointer_cast<IntraProcMessenger>(messenger_);
    if (intra != nullptr) {
        intra->Shutdown();
    }
#else
    auto ipc = std::static_pointer_cast<IpcMessenger>(messenger_);
    if (ipc != nullptr) {
        ipc->Shutdown();
    }
#endif
    int32_t ret = Join();
    MEDIA_LOGI("[MDK-0003] daemon stopped ret=%d", ret);
    return ret;
}

void MediaDaemon::Run()
{
    MEDIA_LOGI("[MDK-0004] daemon enter message loop");
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    // Single-process: drain the service queue directly on the daemon thread.
    auto intra = std::static_pointer_cast<IntraProcMessenger>(messenger_);
    if (intra != nullptr) {
        MessageParcel msg;
        while (intra->WaitAndPop(msg) && started_) {
            HandleMessage(msg);
        }
        MEDIA_LOGI("[MDK-0005a] daemon intra loop exit");
        return;
    }
#endif
    // Multi-process (or injected non-intra messenger): run the MessageLoop;
    // IpcMessenger's reader thread invokes OnReceive() which posts to it.
    loop_.Run();
    MEDIA_LOGI("[MDK-0005b] daemon leave loop");
}

void MediaDaemon::OnReceive(const MessageParcel& msg)
{
    // Forward the inbound message to the daemon's loop so that all instance
    // management happens on the daemon thread. In the
    // single-process path Run() drains the queue directly and never calls
    // OnReceive, so this branch only runs in multi-process mode.
    loop_.Post(msg);
}

void MediaDaemon::HandleMessage(const MessageParcel& msg)
{
    MEDIA_LOGI("[MDK-0009] daemon handle msg, msgId=%d req=%d inst=%d",
               msg.msgId, msg.requestId, msg.instanceId);
    MessageParcel resp = msg;
    switch (msg.msgId) {
        case MSG_CREATE_INSTANCE:
            HandleCreateInstance(msg, resp);
            break;
        case MSG_RELEASE_INSTANCE:
            HandleReleaseInstance(msg, resp);
            break;
        case MSG_QUERY_INSTANCE:
            HandleQueryInstance(msg, resp);
            break;
        case MSG_QUERY_ALL:
            HandleQueryAll(msg, resp);
            break;
        case MSG_HEARTBEAT:
            HandleHeartbeat(msg, resp);
            break;
        case MSG_EXTRACTOR_INIT:
            HandleExtractorInit(msg, resp);
            break;
        case MSG_EXTRACT_THUMBNAIL:
            HandleExtractThumbnail(msg, resp);
            break;
        case MSG_GET_MEDIA_INFO:
            HandleGetMediaInfo(msg, resp);
            break;
        default:
            MEDIA_LOGW("[MDK-0008] unknown msg id=%d", msg.msgId);
            resp.result = MSERR_INVALID_VAL;
            break;
    }
    SendResponse(resp);
}

void MediaDaemon::HandleCreateInstance(const MessageParcel& msg, MessageParcel& resp)
{
    int32_t instanceId = 0;
    auto type = static_cast<InstanceType>(msg.instanceId);
    int32_t ret = MediaService::GetInstance().CreateInstance(
        type, std::to_string(msg.senderUid), false, instanceId);
    resp.result = ret;
    resp.instanceId = instanceId;
    MEDIA_LOGI("[MDK-0006] create ret=%d id=%d", ret, instanceId);
}

void MediaDaemon::HandleReleaseInstance(const MessageParcel& msg, MessageParcel& resp)
{
    resp.result = MediaService::GetInstance().ReleaseInstance(msg.instanceId);
    MEDIA_LOGI("[MDK-000a] release id=%d ret=%d", msg.instanceId, resp.result);
}

void MediaDaemon::HandleQueryInstance(const MessageParcel& msg, MessageParcel& resp)
{
    InstanceInfo info;
    resp.result = MediaService::GetInstance().QueryInstance(msg.instanceId, info);
    resp.instanceId = info.instanceId;
    resp.senderUid = atoi(info.ownerUid.c_str());
    // Encode type/state/background so the client returns real values instead of
    // enum defaults.
    resp.payload.clear();
    AppendI32(resp, static_cast<int32_t>(info.type));
    AppendI32(resp, info.state);
    AppendI32(resp, info.isBackground ? 1 : 0);
    MEDIA_LOGI("[MDK-000b] query id=%d ret=%d type=%d state=%d",
               msg.instanceId, resp.result, static_cast<int32_t>(info.type), info.state);
}

void MediaDaemon::HandleQueryAll(const MessageParcel& msg, MessageParcel& resp)
{
    (void)msg;
    std::vector<InstanceInfo> all;
    resp.result = MediaService::GetInstance().QueryAllInstances(all);
    resp.instanceId = static_cast<int32_t>(all.size());
    // Encode [count] then per instance [id type state bg ownerLen owner] so the
    // client's QueryAllInstances() returns real records.
    resp.payload.clear();
    AppendI32(resp, static_cast<int32_t>(all.size()));
    for (const auto& info : all) {
        AppendI32(resp, info.instanceId);
        AppendI32(resp, static_cast<int32_t>(info.type));
        AppendI32(resp, info.state);
        AppendI32(resp, info.isBackground ? 1 : 0);
        AppendStr(resp, info.ownerUid);
    }
    MEDIA_LOGI("[MDK-000c] queryAll ret=%d count=%d", resp.result, static_cast<int32_t>(all.size()));
}

void MediaDaemon::HandleHeartbeat(const MessageParcel& msg, MessageParcel& resp)
{
    resp.result = MSERR_OK;
    MEDIA_LOGI("[MDK-0007] heartbeat ack inst=%d", msg.instanceId);
}

void MediaDaemon::HandleGetMediaInfo(const MessageParcel& msg, MessageParcel& resp)
{
    // Payload layout: [u32 path length][path bytes]; reject malformed payloads.
    if (msg.payload.size() < sizeof(uint32_t)) {
        MEDIA_LOGW("[MDK-000a] malformed getmediainfo payload inst=%d size=%zu",
                   msg.instanceId, msg.payload.size());
        resp.result = ERR_INVALID_PARAMETER;
        resp.payload.clear();
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        return;
    }
    uint32_t pathLen = 0;
    for (int i = 0; i < 4; ++i) {
        pathLen |= static_cast<uint32_t>(msg.payload[i]) << (i * 8);
    }
    size_t pos = sizeof(uint32_t);
    if (pos + pathLen > msg.payload.size()) {
        MEDIA_LOGW("[MDK-000a] malformed getmediainfo payload inst=%d size=%zu",
                   msg.instanceId, msg.payload.size());
        resp.result = ERR_INVALID_PARAMETER;
        resp.payload.clear();
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        return;
    }
    std::string filePath;
    filePath.assign(reinterpret_cast<const char*>(msg.payload.data() + pos), pathLen);
    // Accept absolute paths only; reject path traversal.
    if (filePath.empty() || filePath.front() != '/' ||
        filePath.find("..") != std::string::npos) {
        MEDIA_LOGW("[MDK-000b] invalid file path inst=%d", msg.instanceId);
        resp.result = ERR_INVALID_PARAMETER;
        resp.payload.clear();
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        return;
    }
    MediaInfo info;
    // Extraction runs synchronously on the daemon thread (container header only).
    resp.result = MediaService::GetInstance().GetMediaInfo(msg.instanceId, filePath, info);
    resp.payload.clear();
    if (resp.result != ERR_OK) {
        // Empty payload on failure; the client maps the error code.
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        MEDIA_LOGI("[MDK-0010] getmediainfo ret=%d inst=%d", resp.result, msg.instanceId);
        return;
    }
    // Payload carries the serialized MediaInfo on success.
    if (!SerializeMediaInfo(info, resp.payload)) {
        MEDIA_LOGE("[MDK-0009] serialize media info fail inst=%d", msg.instanceId);
        resp.result = ERR_NO_MEMORY;
    }
    // Mark the response as MSG_MEDIA_INFO_RESULT; requestId is unchanged.
    resp.msgId = MSG_MEDIA_INFO_RESULT;
    MEDIA_LOGI("[MDK-0010] getmediainfo ret=%d inst=%d", resp.result, msg.instanceId);
}

// Init the extractor instance.
// Req payload: [pathLen][path][mode]. The product links with -fno-rtti, so
// the instance type is verified via QueryInstance before the static cast.
void MediaDaemon::HandleExtractorInit(const MessageParcel& msg, MessageParcel& resp)
{
    size_t pos = 0;
    std::string path;
    int32_t mode = 0;
    auto inst = MediaService::GetInstance().GetInstanceById(msg.instanceId);
    if (inst == nullptr) {
        resp.result = MSERR_INSTANCE_NOT_FOUND;
        return;
    }
    InstanceInfo info;
    if (MediaService::GetInstance().QueryInstance(msg.instanceId, info) != MSERR_OK ||
        info.type != InstanceType::AV_EXTRACTOR) {
        resp.result = MSERR_INSTANCE_NOT_FOUND;
        return;
    }
    if (!ReadPayloadStr(msg.payload, pos, path) || !ReadPayloadI32(msg.payload, pos, mode)) {
        resp.result = MSERR_INVALID_PARAM;
        return;
    }
    auto extractor = std::static_pointer_cast<AVExtractorInstance>(inst);
    HAL_UartDebugPrintf("[MediaDaemon] extractor init req id=%d mode=%d path=%s\r\n",
                        msg.instanceId, mode, path.c_str());
    resp.result = extractor->Init(path, static_cast<ExtractMode>(mode));
    HAL_UartDebugPrintf("[MediaDaemon] extractor init done id=%d ret=%d\r\n", msg.instanceId, resp.result);
    MEDIA_LOGI("[MDK-000e] extractor init id=%d ret=%d", msg.instanceId, resp.result);
}

static void SerializeThumbnailFrame(SurfaceBuffer* surfaceBuffer, int32_t instanceId,
                                    MessageParcel& resp)
{
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    GraphicFrame view = GraphicFrame();
    if (surfaceBuffer->GetFrame(view) != 0) {
        MEDIA_LOGE("[MDK-0010] get frame fail id=%d", instanceId);
        resp.result = MSERR_INVALID_PARAM;
        return;
    }
    const uint32_t uvHeight = (view.height + 1U) / 2U;
    const uint32_t uvSize = view.chunks[0].stride * uvHeight;
    uint32_t uvOffset = view.chunks[0].stride * view.height;
    if (view.chunks[0].size >= uvSize) {
        uvOffset = view.chunks[0].size - uvSize;
    }
    AppendI32(resp, static_cast<int32_t>(view.width));
    AppendI32(resp, static_cast<int32_t>(view.height));
    AppendI32(resp, static_cast<int32_t>(view.chunks[0].stride));
    AppendI32(resp, static_cast<int32_t>(ColorMode::YUV420SP));
    AppendI32(resp, static_cast<int32_t>(uvOffset));
    AppendI64(resp, static_cast<int64_t>(reinterpret_cast<uintptr_t>(view.chunks[0].virAddr)));
    AppendI64(resp, static_cast<int64_t>(static_cast<uintptr_t>(view.chunks[0].phyAddr)));
#else
    MEDIA_LOGE("[MDK-0010] raw frame pointer IPC unsupported in multi-process build");
    resp.result = MSERR_OPERATION_NOT_PERM;
#endif
}

void MediaDaemon::HandleExtractThumbnail(const MessageParcel& msg, MessageParcel& resp)
{
    size_t pos = 0;
    int64_t timePointMs = 0;
    auto inst = MediaService::GetInstance().GetInstanceById(msg.instanceId);
    if (inst == nullptr) {
        resp.result = MSERR_INSTANCE_NOT_FOUND;
        return;
    }
    // Verify the instance type before the static cast (-fno-rtti build).
    InstanceInfo info;
    if (MediaService::GetInstance().QueryInstance(msg.instanceId, info) != MSERR_OK ||
        info.type != InstanceType::AV_EXTRACTOR) {
        resp.result = MSERR_INSTANCE_NOT_FOUND;
        return;
    }
    if (!ReadPayloadI64(msg.payload, pos, timePointMs)) {
        resp.result = MSERR_INVALID_PARAM;
        return;
    }
    auto extractor = std::static_pointer_cast<AVExtractorInstance>(inst);
    SurfaceBuffer* surfaceBuffer = nullptr;
    HAL_UartDebugPrintf("[MediaDaemon] extract req id=%d timeMs=%lld\r\n",
                        msg.instanceId, static_cast<long long>(timePointMs));
    resp.result = extractor->ExtractThumbnail(timePointMs, surfaceBuffer);
    HAL_UartDebugPrintf("[MediaDaemon] extract done id=%d ret=%d\r\n", msg.instanceId, resp.result);
    resp.payload.clear();
    if (resp.result == MSERR_OK && surfaceBuffer != nullptr) {
        SerializeThumbnailFrame(surfaceBuffer, msg.instanceId, resp);
    }
    if (surfaceBuffer != nullptr) {
        // Pointers cannot cross processes: destroy the wrapper after serialization.
        (void)SurfaceBuffer::DestroySurfaceBuffer(surfaceBuffer);
    }
    MEDIA_LOGI("[MDK-000f] extract thumbnail id=%d ret=%d", msg.instanceId, resp.result);
}

void MediaDaemon::SendResponse(MessageParcel& resp)
{
    if (messenger_ != nullptr) {
        int32_t ret = messenger_->Send(resp);
        MEDIA_LOGI("[MDK-000d] response msgId=%d req=%d result=%d sendRet=%d",
                   resp.msgId, resp.requestId, resp.result, ret);
    }
}

} // namespace Media
} // namespace OHOS
