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
constexpr size_t DAEMON_STACK_SIZE = 32 * 1024; // design 3.4

void AppendI32(MessageParcel& resp, int32_t v)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>L(&v);
    resp.payload.insert(resp.payload.end(), p, p + sizeof(v));
}

void AppendStr(MessageParcel& resp, const std::string& s)
{
    AppendI32(resp, static_cast<int32_t>(s.size()));
    resp.payload.insert(resp.payload.end(), s.begin(), s.end());
}

void AppendI64(MessageParcel& resp, int64_t v)
{
    const uint8_t* p = reinterpret_cast<const uint8_t*>L(&v);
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

    // Construct the service-side messenger if not injected.
    if (messenger_ == nullptr) {
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
        // Without an injected pair the daemon has no peer; tests and
        // production single-process builds must inject a shared
        // IntraProcMessengerPair-derived end via SetMessenger().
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
    // management happens on the daemon thread (design 3.2.1 / 3.4). In the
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
            HandleHeartBeat(msg, resp);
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
    // Encode [count] then per instance [id type state bh ownerLen owner] so the
    // client's QueryAllInstances() returns real records (design 4.1.2).
    resp.payload.clear();
    AppendI32(resp, static_cast<int32_t>(all.size()));
    for (const auto& info : all) {
        AppendI32(resp, info.instanceId);
        AppendI32(resp, static_cast<int32_t>(info.type));
        AppendI32(resp, info.state);
        AppendI32(resp, info.isBackground ? 1 : 0);
        AppendI32(resp, info.ownerUid);
    }
    MEDIA_LOGI("[MDK-000c] queryAll ret=%d count=%d", resp.result, static_cast<int32_t>(all.size()));
}

void MediaDaemon::HandleHeartBeat(const MessageParcel& msg, MessageParcel& resp)
{
    resp.result = MSERR_OK;
    MEDIA_LOGI("[MDK-0007] heartbeat ack inst=%d", msg.instanceId);
}

void MediaDaemon::HandleGetMediaInfo(const MessageParcel& msg, MessageParcel& resp)
{
    // 请求负载解码：[u32 路径长度][路径字节]，畸形负载立即拒绝。
    if (msg.payload.size() < sizeof(uint32_t)) {
        MEDIA_LOGW("[MDK-000A] malformed getmediainfo payload inst=%d size=%zu",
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
        MEDIA_LOGW("[MDK-000A] malformed getmediainfo payload inst=%d size=%zu",
                   msg.instanceId, msg.payload.size());
        resp.result = ERR_INVALID_PARAMETER;
        resp.payload.clear();
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        return;
    }
    std::string filePath;
    filePath.assign(reinterpret_cast<const char*>(msg.payload.data() + pos), pathLen);
    // 仅接受绝对路径且拒绝目录穿越片段。
    if (filePath.empty() || filePath.front() != '/' ||
        filePath.find("..") != std::string::npos) {
        MEDIA_LOGW("[MDK-000b] invalid file path inst=%d", msg.instanceId);
        resp.result = ERR_INVALID_PARAMETER;
        resp.payload.clear();
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        return;
    }
    MediaInfo info;
    // 提取在守护线程同步执行（仅解析容器头，< 50ms，design 3.4）
    resp.result = MediaService::GetInstance().GetMediaInfo(msg.instanceId, filePath, info);
    resp.payload.clear();
    if (resp.result != ERR_OK) {
        // 失败时负载为空，客户端按错误码返回。
        resp.msgId = MSG_MEDIA_INFO_RESULT;
        MEDIA_LOGI("[MDK-0010] getmediainfo ret=%d inst=%d", resp.result, msg.instanceId);
        return;
    }
    // 成功时负载携带序列化后的 MediaInfo。
    if (!SerializeMediaInfo(info, resp.payload)) {
        MEDIA_LOGE("[MDK-0009] serialize media info fail inst=%d", msg.instanceId);
        resp.result = ERR_NO_MEMORY;
    }
    // 响应消息类型标记为元信息结果（MSG_MEDIA_INFO_RESULT），requestId 保持不变
    resp.msgId = MSG_MEDIA_INFO_RESULT;
    MEDIA_LOGI("[MDK-0010] getmediainfo ret=%d inst=%d", resp.result, msg.instanceId);
}

// SR20260920846006 3.2.1 step 3-4: init the extractor instance.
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

// SR20260920846006 3.2.1 step 5-7: extract one thumbnail.
// Req payload: [timePointMs i64]; resp payload: [w][h][stride][mode][uvOff][vir i64][phy i64]
void MediaDaemon::HandleExtractThumbnail(const MessageParcel& msg, MessageParcel& resp)
{
    size_t pos = 0;
    int64_t timePointMs = 0;
    auto inst = MediaService::GetInstance().GetInstanceById(msg.instanceId);
    if (inst == nullptr) {
        resp.result = MSERR_INSTANCE_NOT_FOUND;
        return;
    }
    // -fno-rtti build: verify the instance type before the static cast, same
    // as HandleExtractorInit; a foreign instance type would crash on cast.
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
    BufferInfo bufferInfo;
    HAL_UartDebugPrintf("[MediaDaemon] extract req id=%d timeMs=%lld\r\n",
                        msg.instanceId, static_cast<long long>(timePointMs));
    resp.result = extractor->ExtractThumbnail(timePointMs, bufferInfo);
    HAL_UartDebugPrintf("[MediaDaemon] extract done id=%d ret=%d\r\n", msg.instanceId, resp.result);
    resp.payload.clear();
    if (resp.result == MSERR_OK) {
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
        // Zero-copy descriptor: liteos_m is a single address space, so the
        // frame pointers stay valid scross the client boundary. Serialized as
        // [w][h][stride][mode][uvOffset][virAddr][phyAddr] (i64 for pointers).
        // Multi-process builds must NOT ship raw pointers through IPC: the
        // addresses would be invalid in the client process.
        AppendI32(resp, bufferInfo.width);
        AppendI32(resp, bufferInfo.height);
        AppendI32(resp, static_cast<int32_t>(bufferInfo.stride));
        AppendI32(resp, static_cast<int32_t>(bufferInfo.mode));
        AppendI32(resp, static_cast<int32_t>(bufferInfo.offset));
        AppendI64(resp, static_cast<int64_t>(reinterpret_cast<uintptr_t>(bufferInfo.virAddr)));
        AppendI64(resp, static_cast<int64_t>(reinterpret_cast<uintptr_t>(bufferInfo.phyAddr)));
#else
        MEDIA_LOGE("[MDK-0010] raw frame pointer IPC unsupported in multi-process build");
        resp.result = MSERR_OPERATION_NOT_PERM;
#endif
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
