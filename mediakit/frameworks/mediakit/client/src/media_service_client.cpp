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

#include "media_service.h"
#include <map>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>
#include "media_client.h"
#include "recorder_error_mapping.h"
#include "media_errors.h"
#include "media_log.h"
#include "hal_uart_api.h"

namespace OHOS {
namespace Media {

struct MediaServiceClient::ClientContext {
    void EnsureConnected()
    {
        std::lock_guard<std::mutex> lk(mtx);
        connected = true;
    }

    std::mutex mtx;
    bool connected = false;

    // AVExtractor instance id -> media source path.
    std::mutex sourceMtx;
    std::map<int32_t, std::string> extractorSources;
    // Only one extractor instance may be active at a time in browsing scenarios.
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

MediaServiceClient::MediaServiceClient() : context_(std::make_unique<ClientContext>())
{
    callerUid_ = static_cast<int32_t>(::getuid());
    MediaClient::GetInstance().SetCallerUid(callerUid_);
}

MediaServiceClient::~MediaServiceClient() = default;

MediaServiceClient& MediaServiceClient::GetInstance()
{
    static MediaServiceClient inst;
    return inst;
}

MediaSlimErrorCode ToRecorderSlimErrorCode(int32_t msErr)
{
    switch (msErr) {
        case MSERR_OK:
            return MEDIA_SLIM_AVERR_OK;
        case MSERR_INVALID_VAL:
        case MSERR_ALREADY_EXISTS:
        case MSERR_RECORDER_INVALID_CONFIG:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
        case MSERR_INSTANCE_NOT_FOUND:
            return MEDIA_SLIM_AVERR_SESSION_NOT_EXIST;
        case MSERR_OPERSTION_NOT_PERM:
            return MEDIA_SLIM_AVERR_ASSET_ACCESS_DENIED;
        case MSERR_ILLEGAL_STATE:
            return MEDIA_SLIM_AVERR_ILLEGAL_STATE;
        case MSERR_SO_LOAD_FAIL:
        case MSERR_RECORDER_UNSUPPORTED_FORMAT:
        case MSERR_RECORDER_PREPARE_FAIL:
        case MSERR_RECORDER_START_FAIL:
            return MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT;
        case MSERR_SERVICE_UNAVAILABLE:
        case MSERR_NO_MEMORY:
        case MSERR_IPC_FAIL:
        case MSERR_INTERNAL:
        case MSERR_RECORDER_STOP_FAIL:
        case MSERR_RECORDER_GET_SURFACE_FAIL:
        default:
            return MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR;
    }
}

int32_t MediaServiceClient::CreateInstance(InstanceType type, int32_t& outInstanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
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
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    int32_t ret = MediaClient::GetInstance().ReleaseInstance(instanceId);
    {
        std::lock_guard<std::mutex> lk(context_->sourceMtx);
        context_->extractorSources.erase(instanceId);
        if (context_->activeExtractorId == instanceId) {
            context_->activeExtractorId = 0;
        }
    }
    return ret;
}

int32_t MediaServiceClient::QueryInstance(int32_t instanceId, InstanceInfo& outInfo)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().QueryInstance(instanceId, outInfo);
}

int32_t MediaServiceClient::QueryAllInstances(std::vector<InstanceInfo>& outInfos)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().QueryAllInstances(outInfos);
}

void MediaServiceClient::SetCallerUid(int32_t uid)
{
    callerUid_ = uid;
    MediaClient::GetInstance().SetCallerUid(uid);
}

void MediaServiceClient::setCallerTag(int32_t tag)
{
    MediaClient::GetInstance().SetCallerTag(tag);
}

int32_t MediaServiceClient::GetCallerTag() const
{
    return MediaClient::GetInstance().GetCallerTag();
}

int32_t MediaServiceClient::RegisterEventListener(int32_t instanceId, const EventListener& listener)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    int32_t ret = MediaClient::GetInstance().RegisterEventListener(instanceId, listener);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaServiceClient::RegisterEventListener inst=%d uid=%d ret=%d",
        instanceId, callerUid_, ret);
    return ret;
}

int32_t MediaServiceClient::UnregisterEventListener(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    int32_t ret = MediaClient::GetInstance().UnregisterEventListener(instanceId);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaServiceClient::UnregisterEventListener inst=%d uid=%d ret=%d",
        instanceId, callerUid_, ret);
    return ret;
}

int32_t MediaServiceClient::SetAudioProfile(int32_t instanceId, AudioCaptureSourceType type)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetAudioProfile(instanceId, type);
}

int32_t MediaServiceClient::SetVideoProfile(int32_t instanceId, VideoCaptureSourceType type,
    const VideoCaptureProfile& profile)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetVideoProfile(instanceId, type, profile);
}

int32_t MediaServiceClient::SetMediaInfo(int32_t instanceId, const std::vector<AVMetadataItem>& info)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetMediaInfo(instanceId, info);
}

int32_t MediaServiceClient::SetFileOutputProfile(int32_t instanceId, const AVFileOutputProfile& profile)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetFileOutputProfile(instanceId, profile);
}

int32_t MediaServiceClient::PrepareRecorder(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().PrepareRecorder(instanceId);
}

std::string MediaServiceClient::GetRecorderSurface(int32_t instanceId)
{
    MEDIA_LOGI("[GSURF] svc client get surface begin id=%d", instanceId);
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    std::string surfaceInfo = MediaClient::GetInstance().GetRecorderSurface(instanceId);
    MEDIA_LOGI("[GSURF] svc client get surface end id=%d len=%zu empty=%d",
        instanceId, surfaceInfo.size(), surfaceInfo.empty() ? 1 : 0);
    return surfaceInfo;
}

int32_t MediaServiceClient::StartRecorder(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().StartRecorder(instanceId);
}

int32_t MediaServiceClient::StopRecorder(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().RecorderStop(instanceId);
}

int32_t MediaServiceClient::ResetRecorder(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().ResetRecorder(instanceId);
}

int32_t MediaServiceClient::QueryRecordingInfo(int32_t instanceId, AVRecordingInfo& outInfo)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().QueryRecordingInfo(instanceId, outInfo);
}

int32_t MediaServiceClient::SetRecorderCallback(int32_t instanceId, const std::shared_ptr<RecorderCallback>& cb)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetRecorderCallback(instanceId, cb);
}

int32_t MediaServiceClient::GetActiveRecorder(int32_t& outInstanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().GetActiveRecorder(outInstanceId);
}

int32_t MediaServiceClient::QueryAllRecorderLite(std::vector<AVRecordingInfo>& outInfos)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().QueryAllRecorderLite(outInfos);
}

int32_t MediaServiceClient::StopRecorderLite(int32_t instanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().StopRecorderLite(instanceId);
}

int32_t MediaServiceClient::GetActiveAVRecorderLite(int32_t& outInstanceId)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().GetActiveRecorderLite(outInstanceId);
}

int32_t MediaServiceClient::GetRecordingInfo(std::vector<RecordingInfo>& outInfos)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    int32_t ret = MediaClient::GetInstance().GetRecordingInfo(outInfos);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaServiceClient::GetRecordingInfo uid=%d ret=%d count=%d",
        callerUid_, ret, static_cast<int>(outInfos.size()));
    return ret;
}

int32_t MediaServiceClient::SetVideoSource(int32_t instanceId, VideoCaptureSourceType source)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetVideoSource(instanceId, source);
}

int32_t MediaServiceClient::SetVideoProfile(int32_t instanceId, const VideoCaptureProfile& profile)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetVideoProfile(instanceId, profile);
}

int32_t MediaServiceClient::SetFileFormat(int32_t instanceId, MediaFileFormat format)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().SetFileFormat(instanceId, format);
}

int32_t MediaServiceClient::RecorderGetInputSurface(int32_t instanceId, std::shard_ptr<Surface>& outSurface)
{
    context_->EnsureConnected();
    MediaClient::GetInstance().SetCallerUid(callerUid_);
    return MediaClient::GetInstance().RecorderGetInputSurface(instanceId, outSurface);
}

int32_t MediaServiceClient::GetMediaInfo(const std::string& filePath, MediaInfo& outInfo)
{
    context_->EnsureConnected();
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
            // Fall back to a temporary instance when reuse fails.
            MEDIA_LOGW("[MDK-0301] reuse extractor fail id=%d ret=%d, fallback to temp instance",
                       info.instanceId, reuseRet);
            break;
        }
    }
    int32_t instanceId = 0;
    // The single-instance constraint is enforced by MediaService; conflicts
    // surface as MSERR_ALREADY_EXISTS.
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
    // Short-lived META_ONLY query: release the instance right away.
    int32_t rel = MediaClient::GetInstance().ReleaseInstance(instanceId);
    if (ret == ERR_OK && rel != MSERR_OK) {
        MEDIA_LOGW("[MDK-0311] release extractor fail ret=%d", rel);
    } else {
        MEDIA_LOGI("[MDK-0305] IPC release extractor ok id=%d", instanceId);
    }
    return ret;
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
    context_->EnsureConnected();
    return MediaClient::GetInstance().InitExtractor(instanceId, filePath, mode);
}

int32_t MediaServiceClient::ExtractThumbnail(int32_t instanceId, int64_t timePointMs,
                                             SurfaceBuffer*& outSurfaceBuffer)
{
    context_->EnsureConnected();
    return MediaClient::GetInstance().ExtractThumbnail(instanceId, timePointMs, outSurfaceBuffer);
}

} // namespace Media
} // namespace OHOS
