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

#include "av_extractor_lite.h"

#include <map>
#include <new>
#include <string>

#include "media_log.h"
#include "media_service.h"

using OHOS::Media::CodecType;
using OHOS::Media::InstanceType;
using OHOS::Media::MediaBrowserInnerApi;
using OHOS::Media::MediaInfo;
using OHOS::Media::MediaServiceClient;

struct OH_AVExtractor {
    int32_t instanceId = -1;
    std::string uri;
};

struct OH_AVFormat {
    std::map<uint32_t, std::string> stringValues;
    std::map<uint32_t, int64_t> intValues;
    std::map<uint32_t, OH_AVResolution> resolutionValues;
};

extern "C" {

OH_AVExtractor* OH_AVExtractorLite_Create(void)
{
    auto* extractor = new (std::nothrow) OH_AVExtractor();
    if (extractor == nullptr) {
        return nullptr;
    }
    int32_t instanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, instanceId);
    if (ret != 0) {
        MEDIA_LOGE("[MDK-0700] C AVExtractorLite create fail ret=%d", ret);
        delete extractor;
        return nullptr;
    }
    extractor->instanceId = instanceId;
    MEDIA_LOGI("[MDK-0700] C AVExtractorLite create ok id=%d", instanceId);
    return extractor;
}

OH_AVExtractor* OH_AVExtractorLite_Destroy(OH_AVExtractor* extractor)
{
    if (extractor == nullptr) {
        return nullptr;
    }
    MEDIA_LOGI("[MDK-0704] C AVExtractorLite destroy id=%d", extractor->instanceId);
    (void)MediaServiceClient::GetInstance().ReleaseInstance(extractor->instanceId);
    delete extractor;
    return nullptr;
}

OH_AVErrCode OH_AVExtractorLite_SetSource(OH_AVExtractor* extractor, const char* url)
{
    if (extractor == nullptr || url == nullptr || *url == '\0') {
        return AV_ERR_INVALID_VAL;
    }
    extractor->uri = url;
    MEDIA_LOGI("[MDK-0701] C AVExtractorLite setSource id=%d path=%s", extractor->instanceId, url);
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVExtractorLite_Reset(OH_AVExtractor* extractor)
{
    if (extractor == nullptr) {
        return AV_ERR_INVALID_VAL;
    }
    (void)MediaServiceClient::GetInstance().ReleaseInstance(extractor->instanceId);
    extractor->instanceId = -1;
    extractor->uri.clear();
    int32_t newInstanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, newInstanceId);
    if (ret != 0) {
        return AV_ERR_IO;
    }
    extractor->instanceId = newInstanceId;
    MEDIA_LOGI("[MDK-0705] C AVExtractorLite reset newId=%d", newInstanceId);
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVExtractorLite_GetMediaBaseInfo(OH_AVExtractor* extractor, OH_AVFormat* avMetadata)
{
    if (extractor == nullptr || avMetadata == nullptr || extractor->uri.empty()) {
        return AV_ERR_INVALID_VAL;
    }
    MediaInfo info;
    MEDIA_LOGI("[MDK-0702] C AVExtractorLite getMediaBaseInfo enter id=%d path=%s",
               extractor->instanceId, extractor->uri.c_str());
    int32_t ret = MediaBrowserInnerApi::GetMediaInfoSync(extractor->uri, info);
    MEDIA_LOGI("[MDK-0703] C AVExtractorLite getMediaBaseInfo done ret=%d", ret);
    if (ret != 0) {
        return AV_ERR_IO;
    }
    avMetadata->stringValues[AVMetadataItem_CommonMIMETypeKey] = info.format;
    avMetadata->intValues[AVMetadataItem_CommonMediaDurationKey] = info.duration;
    avMetadata->intValues[AVMetadataItem_CommonBitrateKey] = info.bitrate;
    if (info.videoTrack.codecType == CodecType::CODEC_TYPE_VIDEO) {
        avMetadata->stringValues[AVMetadataItem_VideoResolutionKey] =
            std::to_string(info.videoTrack.width) + "x" + std::to_string(info.videoTrack.height);
        avMetadata->resolutionValues[AVMetadataItem_VideoResolutionKey] =
            OH_AVResolution { info.videoTrack.width, info.videoTrack.height };
        avMetadata->intValues[AVMetadataItem_VideoFrameRateKey] = info.videoTrack.fps;
        avMetadata->stringValues[AVMetadataItem_VideoCodecNameKey] = info.videoTrack.codecName;
    }
    if (info.audioTrack.codecType == CodecType::CODEC_TYPE_AUDIO) {
        avMetadata->intValues[AVMetadataItem_AudioSampleRateKey] = info.audioTrack.sampleRate;
        avMetadata->intValues[AVMetadataItem_AudioChannelsKey] = info.audioTrack.channels;
        avMetadata->stringValues[AVMetadataItem_AudioCodecNameKey] = info.audioTrack.codecName;
    }
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVExtractorLite_GetFrameByTime(OH_AVExtractor* extractor, int32_t timeMs,
                                                OH_PixelMapNative** pixelMap)
{
    (void)extractor;
    (void)timeMs;
    (void)pixelMap;
    return AV_ERR_UNSUPPORTED;
}

OH_AVFormat* OH_AVFormat_Create(void)
{
    return new (std::nothrow) OH_AVFormat();
}

void OH_AVFormat_Destroy(OH_AVFormat* format)
{
    delete format;
}

bool OH_AVFormat_SetStringValue(OH_AVFormat* format, uint32_t key, const char* value)
{
    if (format == nullptr || value == nullptr) {
        return false;
    }
    format->stringValues[key] = value;
    return true;
}

bool OH_AVFormat_SetInt64Value(OH_AVFormat* format, uint32_t key, int64_t value)
{
    if (format == nullptr) {
        return false;
    }
    format->intValues[key] = value;
    return true;
}

bool OH_AVFormat_GetStringValue(const OH_AVFormat* format, uint32_t key, const char** value)
{
    if (format == nullptr || value == nullptr) {
        return false;
    }

    auto it = format->stringValues.find(key);
    if (it == format->stringValues.end()) {
        return false;
    }
    *value = it->second.c_str();
    return true;
}

bool OH_AVFormat_GetInt64Value(const OH_AVFormat* format, uint32_t key, int64_t* value)
{
    if (format == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->intValues.find(key);
    if (it == format->intValues.end()) {
        return false;
    }
    *value = it->second;
    return true;

}

bool OH_AVFormat_SetResolutionValue(OH_AVFormat* format, uint32_t key, OH_AVResolution value)
{
    if (format == nullptr) {
        return false;
    }
    format->resolutionValues[key] = value;
    return true;
}

bool OH_AVFormat_GetResolutionValue(const OH_AVFormat* format, uint32_t key, OH_AVResolution* value)
{
    if (format == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->resolutionValues.find(key);
    if (it == format->resolutionValues.end()) {
        return false;
    }
    *value = it->second;
    return true;
}
}