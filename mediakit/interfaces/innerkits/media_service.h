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
namespace Media {

enum class InstanceType : int32_t {
    AV_PLAYER = 0,
    AV_RECORDER = 1,
    AV_EXTRACTOR = 2,
};

enum class InstanceState : int32_t {
    IDLE = 0,
    RUN = 1,
    STOPPED = 2,
    RELEASED = 3,
};

struct InstanceInfo {
    int32_t instanceId = 0;
    InstanceType type = InstanceType::AV_PLAYER;
    std::string ownerUid;
    int32_t state = static_cast<int32_t>(InstanceState::IDLE);
    bool isBackground = false;
};

struct InstanceEvent {
    int32_t instanceId = 0;
    std::string type;
    int32_t code = 0;
    std::string extra;
};

using EventListener = std::function<void(const InstanceEvent&)>;

struct ExtractorMediaInfo {
    std::string fileType;
    int64_t durationMs = 0;
    uint32_t bitRate = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
    int64_t fileSize = 0;
};


class MediaServiceClient {
public:
    static MediaServiceClient& GetInstance();

    int32_t CreateInstance(InstanceType type, int32_t& outInstanceid);
    int32_t ReleaseInstance(int32_t instanceId);
    int32_t QueryInstance(int32_t instanceId, InstanceInfo& outInfo);
    int32_t QueryAllInstances(std::vector<InstanceInfo>& outInfos);
    int32_t RegisterEventListener(int32_t instanceId, const EventListener& listener);

    int32_t SetExtractorSource(int32_t instanceId, const std::string& source);
    int32_t GetExtractorMediaInfo(int32_t instanceId, ExtractorMediaInfo& ountInfo);

    int32_t GetMediaInfo(const std::string& filePath, MediaInfo& outInfo);

    int32_t InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode );
    int32_t ExtractThumbnail(int32_t instanceId, int64_t timePointMs, BufferInfo& outBufferInfo);

private:
    MediaServiceClient();
    ~MediaServiceClient();
    MediaServiceClient(const MediaServiceClient&) = delete;
    MediaServiceClient& operator=(const MediaServiceClient&) = delete;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class MediaBrowserInnerApi {
public:
    using MediaInfoCallback = std::function<void(int32_t errCode, const MediaInfo& info)>;

    static void GetMediaInfo(const std::string& filePath, const MediaInfoCallback& callback);

    static int32_t GetMediaInfoSync(const std::string& filePath, MediaInfo& info);

    MediaBrowserInnerApi() = delete;
    ~MediaBrowserInnerApi() = delete;
};
} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_SERVICE_H