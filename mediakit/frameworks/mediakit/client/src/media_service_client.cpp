/*
* Copyright (r) 2026 Huawei Device Co., Ltd.
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
*/

#include "media_service.h"
#include <map>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <utility>
#include <vector>
#include "media_client.h"
#include "media_errors.h"
#include "media_log.h"

namespace OHOS {
namespace Media {

struct MediaServiceClient::Impl {
    void EnsureConnected()
    {
        std::lock_guard<std::mutex> lk(mtx);
        connected = true;
    }

    std::mutex mtx;
    bool connected = false;

    std::mutex sourceMtx;
    std::map<int32_t, std::string> extractorSources;
    int32_t activeExtractorId = 0;

    int32_t DeactivateOtherExtractorLocked(int32_t instanceId)
    {
        if ((activeExtractorId <= 0) || (activeExtractorId == instanceId)) {
            return 0;
        }
        int32_t oldId = activeExtractorId;
        extractorSources.erase(oldId);
        activeExtractorId = 0;
        return oldId;
    }
};

MediaServiceClient::MediaServiceClient() : impl_(std::make_unique<Impl>()) {}

MediaServiceClient::~MediaServiceClient() = default;

MediaServiceClient& MediaServiceClient::GetInstance()
{
    static MediaServiceClient inst;
    return inst;
}

int32_t MediaServiceClient::CreateInstance(InstanceType type, int32_t& outInstanceId)
{
    impl_->EnsureConnected();
    switch (type) {
        case InstanceType::AV_PLAYER:
            return MediaClient::GetInstance().CreatePlayer(outInstanceId);
        case InstanceType::AV_RECORDER:
            return MediaClient::GetInstance().CreateRecorder(outInstanceId);
        case InstanceType::AV_EXTRACTOR:
            return MediaClient::GetInstance().CreateExtractor(outInstanceId);
        default:
            return MSERR_INVALID_VAL;
    }
}

int32_t MediaServiceClient::ReleaseInstance(int32_t instanceId)
{
    impl_->EnsureConnected();
    int32_t ret = MediaClient::GetInstance().ReleaseInstance(instanceId);
    {
        std::lock_guard<std::mutex> lk(impl_->sourceMtx);
        impl_->extractorSources.erase(instanceId);
        if (impl_->activeExtractorId == instanceId) {
            impl_->activeExtractorId = 0;
        }
    }
    return ret;
}

int32_t MediaServiceClient::QueryInstance(int32_t instanceId, InstanceInfo& outInfo)
{
    impl_->EnsureConnected();
    return MediaClient::GetInstance().QueryInstance(instanceId, outInfo);
}

int32_t MediaServiceClient::QueryAllInstances(std::vector<InstanceInfo>& outInfos)
{
    impl_->EnsureConnected();
    return MediaClient::GetInstance().QueryAllInstances(outInfos);
}

int32_t MediaServiceClient::RegisterEventListener(int32_t instanceId, const EventListener& listener)
{
    (void)instanceId;
    (void)listener;
    return MSERR_OK;
}

int32_t MediaServiceClient::GetMediaInfo(const std::string& filePath, MediaInfo& outInfo)
{
    impl_->EnsureConnected();
    std::vector<InstanceInfo> infos;
    if (MediaClient::GetInstance().QueryAllInstances(infos) == MSERR_OK) {
        for (const auto& info : infos) {
            if (info.type != InstanceType::AV_EXTRACTOR) {
                continue;
            }
            MEDIA_LOGI("[MDK-0300] reuse extractor id=%d for getmediainfo path=%s",
                       info.instanceId, filePath.c_str());
            int32_t reuseRet = MediaClient::GetInstance().GetMediaInfo(info.instanceId, filePath, outInfo);
            if (reuseRet == ERR_OK) {
                return reuseRet;
            }
            MEDIA_LOGW("[MDK-0301] reuse extractor fail id=%d ret=%d, fallback to temp instance",
                        info.instanceId, reuseRet);
            break;
        }
    }
    int32_t instanceId = 0;
    MEDIA_LOGI("[MDK-0301] IPC create extractor begin path=%s", filePath.c_str());
    int32_t ret = MediaClient::GetInstance().CreateExtractor(instanceId);
    if (ret != MSERR_OK) {
        MEDIA_LOGW("[MDK-0310] create extractor fail ret=%d", ret);
        return ERR_INSTANCE_BUSY;
    }
    MEDIA_LOGI("[MDK-0302] IPC create extractor ok id=%d", instanceId);
    MEDIA_LOGI("[MDK-0303] IPC getmediainfo request id=%d path=%s", instanceId, filePath.c_str());
    ret = MediaClient::GetInstance().GetMediaInfo(instanceId, filePath, outInfo);
    MEDIA_LOGI("[MDK-0304] IPC getmediainfo response id=%d ret=%d", instanceId, ret);
    int32_t rel = MediaClient::GetInstance().ReleaseInstance(instanceId);
    if (ret == ERR_OK && rel != MSERR_OK) {
        MEDIA_LOGW("[MDK-0311] release extractor fail ret=%d", rel);
    } else {
        MEDIA_LOGI("[MDK-0305] IPC release extractor ok id=%d", instanceId);
    }
    return ret;
}

int32_t MediaServiceClient::SetExtractorSource(int32_t instanceId, const std::string& source)
{
    impl_->EnsureConnected();
    if ((instanceId <= 0) || source.empty()) {
        return MSERR_INVALID_VAL;
    }
    int32_t oldIdToRelease = 0;
    {
        std::lock_guard<std::mutex> lk(impl_->sourceMtx);
        oldIdToRelease = impl_->DeactivateOtherExtractorLocked(instanceId);
        impl_->extractorSources.clear();
        impl_->extractorSources[instanceId] = source;
        impl_->activeExtractorId = instanceId;
    }
    if (oldIdToRelease > 0) {
        (void)MediaClient::GetInstance().ReleaseInstance(oldIdToRelease);
    }
    MEDIA_LOGI("[MDK-0312] set extractor source id=%d path=%s", instanceId, source.c_str());
    return MSERR_OK;
}

int32_t MediaServiceClient::GetExtractorMediaInfo(int32_t instanceId, ExtractorMediaInfo& outInfo)
{
    impl_->EnsureConnected();
    std::string source;
    int32_t oldIdToRelease = 0;
    {
        std::lock_guard<std::mutex> lk(impl_->sourceMtx);
        auto it = impl_->extractorSources.find(instanceId);
        if (it == impl_->extractorSources.end()) {
            MEDIA_LOGW("[MDK-0313] extractor source not set id=%d", instanceId);
            return MSERR_INVALID_VAL;
        }
        source = it->second;
        oldIdToRelease = impl_->DeactivateOtherExtractorLocked(instanceId);
        impl_->extractorSources.clear();
        impl_->extractorSources[instanceId] = source;
        impl_->activeExtractorId = instanceId;
    }
    if (oldIdToRelease > 0) {
        (void)MediaClient::GetInstance().ReleaseInstance(oldIdToRelease);
    }
    MediaInfo info;
    int32_t ret = MediaClient::GetInstance().GetMediaInfo(instanceId, source, info);
    if (ret != ERR_OK) {
        return ret;
    }
    outInfo.fileType = info.format;
    outInfo.durationMs = info.duration;
    outInfo.bitRate = static_cast<uint32_t>(info.bitrate > 0 ? info.bitrate : 0);
    outInfo.width = static_cast<uint32_t>(info.videoTrack.width > 0 ? info.videoTrack.width : 0);
    outInfo.height = static_cast<uint32_t>(info.videoTrack.height > 0 ? info.videoTrack.height : 0);
    outInfo.fps = static_cast<uint32_t>(info.videoTrack.fps > 0 ? info.videoTrack.fps : 0);
    outInfo.fileSize = info.fileSize;
    return ERR_OK;
}

int32_t MediaBrowserInnerApi::GetMediaInfoSync(const std::string& filePath, MediaInfo& info)
{
    MEDIA_LOGI("[MDK-0300] SDK getMediaInfo enter path=%s", filePath.c_str());
    if (filePath.empty()) {
        MEDIA_LOGW("[MDK-0300] SDK getMediaInfo empty path");
        return ERR_INVALID_PARAMETER;
    }
    int32_t ret = MediaServiceClient::GetInstance().GetMediaInfo(filePath, info);
    MEDIA_LOGI("[MDK-0304] SDK getMediaInfo return ret=%d path=%s", ret, filePath.c_str());
    return ret;
}

void MediaBrowserInnerApi::GetMediaInfo(const std::string& filePath,
                                        const MediaInfoCallback& callback)
{
    std::string path = filePath;
    std::thread([path, callback]() {
        MediaInfo info;
        int32_t errCode = GetMediaInfoSync(path, info);
        MEDIA_LOGI("[MDK-0306] SDK async callback ret=%d path=%s", errCode, path.c_str());
        if (callback) {
            callback(errCode, info);
        }
    }).detach();
}

int32_t MediaServiceClient::InitExtractor(int32_t instanceId, const std::string& filePath, ExtractMode mode)
{
    impl_->EnsureConnected();
    return MediaClient::GetInstance().InitExtractor(instanceId, filePath, mode);
}

int32_t MediaServiceClient::ExtractThumbnail(int32_t instanceId, int64_t timePointMs,
                                             BufferInfo& outBufferInfo)
{
    impl_->EnsureConnected();
    return MediaClient::GetInstance().ExtractThumbnail(instanceId, timePointMs, outBufferInfo);
}

} // namespace Media
} // namespace OHOS