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

#ifndef OHOS_MEDIA_MEDIAKIT_FRAMEWORK_CLIENT_MEDIA_CLIENT_H
#define OHOS_MEDIA_MEDIAKIT_FRAMEWORK_CLIENT_MEDIA_CLIENT_H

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
class SurfaceBuffer;

namespace Media {

// Client-side stub that translates Inner API calls into messages and waits
// for the daemon's response.
class MediaClient : public IMessageReceiver {
public:
    static MediaClient& GetInstance();

    // Inject the messenger used to reach the daemon. Must be called before
    // any Create/Release/Query call.
    void SetMessenger(std::shared_ptr<IMessageTransceiver> messenger);

    int32_t CreatePlayer(int32_t& outInstanceId);
    int32_t CreateRecorder(int32_t& outInstanceId);
    int32_t CreateExtractor(int32_t& outInstanceId);
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo);
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos);

    // Requests the basic media info of an instanceId.
    // Returns MediaInfoErrCode (positive) or MSERR_* (negative).
    int32_t GetMediaInfo(int32_t instanceId, const std::string& filePath, MediaInfo& outInfo);

    // Thumbnail scenario entry points.
    int32_t InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int32_t instanceId, int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer);

    // IMessageReceiver: invoked by the messenger for inbound responses /
    // notifications. Wakes any pending synchronous caller.
    void OnReceive(const MessageParcel& msg) override;

private:
    MediaClient();
    ~MediaClient() override;
    MediaClient(const MediaClient&) = delete;
    MediaClient& operator=(const MediaClient&) = delete;

    static constexpr int32_t SEND_WAIT_TIMEOUT_MS = 2000;

    // payload is the optional request payload (e.g. the file path for MSG_GET_MEDIA_INFO).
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

#endif // OHOS_MEDIA_MEDIAKIT_FRAMEWORK_CLIENT_MEDIA_CLIENT_H
