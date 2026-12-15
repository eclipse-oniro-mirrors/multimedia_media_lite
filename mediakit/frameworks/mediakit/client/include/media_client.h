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

#ifndef OHOS_MEDIA_MEDIakit_FRAMEWORK_CLIENT_MEDIA_CLIENT_H
#define OHOS_MEDIA_MEDIakit_FRAMEWORK_CLIENT_MEDIA_CLIENT_H

#include "imessage_transceiver.h"
#include "media_info.h"
#include "media_data_types.h"
#include "media_service.h"
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>

namespace OHOS {
namespace Media {

// Client-side stub that translates Inner API calls into messages and waits
// for the daemon's response (design 3.2.2). In single-process mode the same
// IntraProcMessenger instance is shared with MediaDaemon; in multi-process
// mode the client connects to the daemon via IpcMessenger.
class MediaClient : public IMessageReceiver {
public:
    static MediaClient& GetInstance();

    // Inject the messenger used to reach the daemon. Must be called before
    // any Create/Release/Query call. The client installs itself as the
    // messenger's receiver so that responses are routed here.
    void SetMessenger(std::shared_ptr<IMessageTransceiver> messenger);

    int32_t CreatePlayer(int32_t& outInstanceId);
    int32_t CreateRecorder(int32_t& outInstanceId);
    int32_t CreateExtractor(int32_t& outInstanceId);
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo);
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos);

    // 请求指定 instanceId 的媒体基本属性（SR20260920846441）。
    // 将文件路径序列化进消息负载，并从响应中解码 MediaInfo。
    // 返回 MediaInfoErrCode（正值）或 MSERR_*（负值）。
    int32_t GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo);

    // SR20260920846006: thumbnail scenario entry points.
    int32_t InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int32_t instanceId, int64_t timePointMs, BufferInfo& outBufferInfo);

    // IMessageReceiver: invoked by the messenger for inbound responses /
    // notifications. Wakes any pending synchronous caller.
    void OnReceive(const MessageParcel& msg) override;

private:
    MediaClient();
    ~MediaClient() override;
    MediaClient(const MediaClient&) = delete;
    MediaClient& operator=(const MediaClient&) = delete;

    static constexpr int32_t SEND_WAIT_TIMEOUT_MS = 2000;

    // payload 为可选请求负载（如 MSG_GET_MEDIA_INFO 携带的文件路径）
    int32_t SendAndWait(int32_t msgId, int32_t instanceId, MessageParcel& resp,
                        const std::vector<uint8_t>& payload = {});
    int32_t SendAndWaitPayload(int32_t msgId, int32_t instanceId,
                               const std::vector<uint8_t>& payload, MessageParcel& resp,
                               int32_t timeoutMs = SEND_WAIT_TIMEOUT_MS);
    int32_t WaitResponse(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs);
    int32_t WaitIntraProc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs);
    int32_t WaitIpc(const MessageParcel& req, MessageParcel& resp, int32_t timeoutMs);

    std::shared_ptr<IMessageTransceiver> messenger_;
    std::mutex mtx_;
    std::condition_variable cv_;
    std::map<int32_t, MessageParcel> pending_;  // requestId -> response
    std::atomic<int32_t> nextRequestId_{1};
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_FRAMEWORK_CLIENT_MEDIA_CLIENT_H
