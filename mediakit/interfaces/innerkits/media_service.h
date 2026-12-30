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

#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "media_info.h"
#include "media_data_types.h"

namespace OHOS {
class SurfaceBuffer;

namespace Media {

// Instance categories managed by MediaService.
enum class InstanceType : int32_t {
    AV_PLAYER    = 0,
    AV_RECORDER  = 1,
    AV_EXTRACTOR = 2,
};

// Instance runtime state.
enum class InstanceState : int32_t {
    IDLE = 0,
    RUN = 1,
    STOPPED = 2,
    RELEASED = 3,
};

struct InstanceInfo {
    int32_t instanceId     = 0;
    InstanceType type      = InstanceType::AV_PLAYER;
    std::string ownerUid;    // UID of the creating app
    int32_t state          = static_cast<int32_t>(InstanceState::IDLE);
    bool isBackground      = false;
};

// Event callback delivered to the client.
struct InstanceEvent {
    int32_t instanceId = 0;
    std::string type;      // "stateChange", "error", "info", ...
    int32_t code       = 0;
    std::string extra;
};

using EventListener = std::function<void(const InstanceEvent&)>;

// Legacy media info struct for the old AVExtractor browsing API.
// Prefer MediaInfo from media_info.h in new code.
struct ExtractorMediaInfo {
    std::string fileType;
    int64_t durationMs = 0;
    uint32_t bitRate   = 0;
    uint32_t width     = 0;
    uint32_t height    = 0;
    uint32_t fps       = 0;
    int64_t fileSize   = 0;
};

// Inner API exposed to system applications.
// In single-process mode this directly drives the in-process MediaService;
// in multi-process mode it serializes requests through IpcMessenger.
class MediaServiceClient {
public:
    static MediaServiceClient& GetInstance();

    int32_t CreateInstance(InstanceType type, int32_t& outInstanceid);
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo);
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos);
    int32_t RegisterEventListener(int32_t instanceId, const EventListener& listener);

    // Returns basic media properties of a local file (container/duration/
    // bitrate/tracks), creating an AV_EXTRACTOR instance on demand.
    // Returns a MediaInfoErrCode (see media_info.h).
    int32_t GetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    // Thumbnail scenario entry points.
    int32_t InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode);
    int32_t ExtractThumbnail(int32_t instanceId, int64_t timePointMs, SurfaceBuffer*& outSurfaceBuffer);

private:
    MediaServiceClient();
    ~MediaServiceClient();
    MediaServiceClient(const MediaServiceClient&) = delete;
    MediaServiceClient& operator=(const MediaServiceClient&) = delete;

    struct ClientContext;
    std::unique_ptr<ClientContext> context_;
};

// Internal media-browsing API for system apps, with an async (callback)
// variant and a sync variant. Defined here to keep the header-only inner
// API consistent with MediaServiceClient.
class MediaBrowserInnerApi {
public:
    using MediaInfoCallback = std::function<void(int32_t errCode, const MediaInfo& info)>;

    // Async variant: submits the request on a worker thread and invokes the
    // callback there when extraction completes. errCode follows
    // MediaInfoErrCode.
    static void GetMediaInfo(const std::string& filePath, const MediaInfoCallback& callback);

    // Sync variant: blocks the calling thread until extraction completes.
    // Returns a MediaInfoErrCode; fills info on success.
    static int32_t GetMediaInfoSync(const std::string& filePath, MediaInfo& info);

    MediaBrowserInnerApi() = delete;
    ~MediaBrowserInnerApi() = delete;
};
} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H
