/*
 * Copyright (c) 2024-2025 Huawei Device Co., Ltd.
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

#include "media_slim_avextractor.h"         // DAPI 公共类型
#include "av_extractor_lite.h" // DAPI 声明（待补充，签名以本文件为准）
#include "media_log.h"                    // 依赖 include_dirs 含 mediakit/common/message
#include "media_service.h"                       // 依赖 include_dirs 含 interfaces/innerkits
#include <map>
#include <new>
#include <string>
#include <vector>

using OHOS::Media::CodecType;
using OHOS::Media::MediaBrowserInnerApi;
using OHOS::Media::MediaInfo;

namespace {

struct FormatValue {
    enum class Type {
        INT32,
        INT64,
        DOUBLE,
        STRING,
        BUFFER,
        RESOLUTION,
    };
    Type type = Type::INT32;
    int32_t i32 = 0;
    int64_t i64 = 0;
    double dbl = 0.0;
    std::string str;
    std::vector<uint8_t> buffer;
    MediaSlimResolution resolution { 0, 0 };
};

MediaSlimErrorCode MapOhError(OH_AVEerrCode code)
{
    switch (code)
    {
        case AV_ERR_OK:
            return MEDIA_SLIM_AVERR_OK;
        case AV_ERR_INVALID_VAL:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
        case AV_ERR_NO_MEMORY:
            return MEDIA_SLIM_AVERR_SERVICE_ABNORMAL;
        case AV_ERR_UNSUPPORTED:
            return MEDIA_SLIM_AVERR_UNSUPPORTED_CAPABILITY;
        case AV_ERR_IO:
            return MEDIA_SLIM_AVERR_ASSET_NOT_FOUND;
        default:
            return MEDIA_SLIM_AVERR_SERVICE_ABNORMAL;
    }
}

MediaSlimErrorCode MapMediaInfoError(int32_t ret)
{
    switch (code)
    {
        case 0:
            return MEDIA_SLIM_AVERR_OK;
        case 5400101:
            return MEDIA_SLIM_AVERR_NOT_FOUND;
        case 5400102:
            return MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT;
        case 5400103:
            return MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT;
        case 5400104:
            return MEDIA_SLIM_AVERR_SERVICE_ABNORMAL;
        case 5400105:
            return MEDIA_SLIM_AVERR_ILLEGAL_STATE;
        case 5400106:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
        default:
            return MEDIA_SLIM_AVERR_SERVICE_ABNORMAL;
    }
}

struct MediaSlim_Format {
    std::map<std::string, FormatValue> items;
};

struct MediaSlim_AVExtractor {
    OH_AVExtractor *impl = nullptr;
    std::string uri;
};

extern "C" {
const char *MediaSlim_GetErrorCodeString(MediaSlimErrorCode code)
{
    switch (code) {
        case MEDIA_SLIM_AVERR_OK:
            return "ok";
        case MEDIA_SLIM_AVERR_INVALID_PARAM:
            return "invalid parameter";
        case MEDIA_SLIM_AVERR_SESSION_NOT_EXIST:
            return "session not exist";
        case MEDIA_SLIM_AVERR_SERVICE_ABNORMAL:
            return "service abnormal";
        case MEDIA_SLIM_AVERR_ILLEGAL_STATE:
            return "illegal state";
        case MEDIA_SLIM_AVERR_UNSUPPORTED_CAPABILITY:
            return "unsupported capability";
        case MEDIA_SLIM_AVERR_OPERATION_TIMEOUT:
            return "operation timeout";
        case MEDIA_SLIM_AVERR_ASSET_NOT_FOUND:
            return "asset not found";
        case MEDIA_SLIM_AVERR_NETWORK_FAILED:
            return "network failed";
        case MEDIA_SLIM_AVERR_ASSET_ACCESS_DENIED:
            return "asset access denied";
        default:
            return "unknown";
    }
}

MediaSlim_Format *MediaSlim_FormatCreate(void)
{
    return new (std::nothrow) MediaSlim_Format();
}

void MediaSlim_FormatDestroy(MediaSlim_Format *format)
{
    delete format;
}

MediaSlimErrorCode MediaSlim_FormatSetInt32(MediaSlim_Format *format, const char *key, int32_t value)
{
    if (format == nullptr || key == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::INT32;
    item.i32 = value;
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatSetInt64(MediaSlim_Format *format, const char *key, int64_t value)
{
    if (format == nullptr || key == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::INT64;
    item.i64 = value;
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatSetDouble(MediaSlim_Format *format, const char *key, double value)
{
    if (format == nullptr || key == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::DOUBLE;
    item.dbl = value;
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatSetString(MediaSlim_Format *format, const char *key, const char *value)
{
    if (format == nullptr || key == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::STRING;
    item.str = value;
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatSetBuffer(MediaSlim_Format *format, const char *key,
                                             const void *data, size_t size)
{
    if (format == nullptr || key == nullptr || (data == nullptr && size != 0)) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    constexpr size_t maxBufferSize = 64 * 1024 * 1024;
    if (size > maxBufferSize) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::BUFFER;
    if (data != nullptr && size != 0) {
        const uint8_t *begin = static_cast<const uint8_t *>(data);
        item.buffer.assign(begin, begin + size);
    }
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatSetResolution(MediaSlim_Format *format, const char *key,
                                                 const MediaSlimResolution *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    FormatValue item;
    item.type = FormatValue::Type::RESOLUTION;
    item.resolution = *value;
    format->items[key] = item;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetInt32(MediaSlim_Format *format, const char *key, int32_t *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::INT32) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *value = it->second.i32;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetInt64(MediaSlim_Format *format, const char *key, int64_t *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::INT64) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *value = it->second.i64;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetDouble(MediaSlim_Format *format, const char *key, double *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::DOUBLE) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *value = it->second.dbl;
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetString(MediaSlim_Format *format, const char *key, const char **value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::STRING) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *value = it->second.str.c_str();
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetBuffer(MediaSlim_Format *format, const char *key,
                                             const char **data, size_t *size)
{
    if (format == nullptr || key == nullptr || data == nullptr || size == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::BUFFER) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *data = it->second.buffer.empty() ? nullptr : it->second.buffer.data();
    *value = it->second.buffer.size();
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_FormatGetResolution(MediaSlim_Format *format, const char *key,
                                                 MediaSlimResolution *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::RESOLUTION) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    *value = it->second.resolution;
    return MEDIA_SLIM_AVERR_OK;
}

uint32_t MediaSlim_FormatGetItemCount(const MediaSlim_Format *format)
{
    return format != nullptr ? static_cast<uint32_t>(format->items.size()) : 0;
}

MediaSlimErrorCode MediaSlim_FormatGetKeys(const MediaSlim_Format *format, uint32_t index, const char **key)
{
    if (format == nullptr || key == nullptr || index >= format->items.size()) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    uint32_t i = 0;
    for (const auto &item : format->items) {
        if (i == index) {
            *key = item.first.c_str();
            return MEDIA_SLIM_AVERR_OK;
        }
        i++;
    }
    return MEDIA_SLIM_AVERR_INVALID_PARAM;
}

MediaSlim_AVExtractor *MediaSlim_AVExtractor_Create()
{
    auto *extractor = new (std::nothrow) MediaSlim_AVExtractor();
    if (extractor == nullptr) {
        return nullptr;
    }
    extractor->impl = OH_AVExtractorLite_Create();
    if (extractor->impl == nullptr) {
        MEDIA_LOGE("[MDK-0710] slim extractor create fail");
        delete extractor;
        return nullptr;
    }
    MEDIA_LOGE("[MDK-0710] slim extractor create ok");
    return extractor;
}

MediaSlimErrorCode MediaSlim_AVExtractor_SetMediaSource(MediaSlim_AVExtractor *extractor , const char *url)
{
    if (extractor == nullptr || extractor->impl == nullptr || url == nullptr || *url == '\0') {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    OH_AVErrCode ret = OH_AVExtractorLite_SetSource(extractor->impl, url);
    if (ret == AV_ERR_OK ) {
        extractor->uri = url;
    }
    MEDIA_LOGI("[MDK-0711] slim setMediaSource ret=%d path=%s", static_cast<int>(ret), url);
    return MapOhError(ret);
}

MediaSlimErrorCode MediaSlim_AVExtractor_GetMediaBaseInfo(MediaSlim_AVExtractor *extractor , MediaSlim_Format *data)
{
    if (extractor == nullptr || extractor->impl == nullptr || data == nullptr || extractor->uri.empty()) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    MediaInfo info;
    MEDIA_LOGI("[MDK-0712] slim getMediaBaseInfo enter path=%s", extractor->uri.c_str());
    int32_t ret = MediaBrowserInnerApi::GetMediaInfoSync(extractor->uri, info);
    MediaSlimErrorCode err = MapMediaInfoError(ret);
    MEDIA_LOGI("[MDK-0712] slim getMediaBaseInfo done ret=%d err=%s", ret, static_cast<int>(err));
    if (err != MEDIA_SLIM_AVERR_OK) {
        return err;
    }
    (void)MediaSlim_FormatSetString(data, MEDIA_SLIM_KEY_MIME_TYPE, info.format.c_str());
    (void)MediaSlim_FormatSetInt64(data, MEDIA_SLIM_KEY_MEDIA_DURATION, info.duration);
    (void)MediaSlim_FormatSetInt64(data, MEDIA_SLIM_KEY_BITRATE, info.bitrate);
    if (info.videoTrack.codecType == CodecType::CODEC_TYPE_VIDEO) {
        MediaSlimResolution resolution {info.videoTrack.width, info.videoTrack.height};
        (void)MediaSlim_FormatSetResolution(data, MEDIA_SLIM_KEY_VIDEO_RESOLUTION, &resolution);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_VIDEO_FRAME_RATE, info.videoTrack.fps);
        (void)MediaSlim_FormatSetString(data, MEDIA_SLIM_KEY_VIDEO_CODEC_NAME,
                                         info.videoTrack.codecName.c_str());
    }
    if (info.videoTrack.codecType == CodecType::CODEC_TYPE_AUDIO) {
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_AUDIO_SAMPLE_RATE,
                                         info.audioTrack.sampleRate);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_AUDIO_CHANNELS,
                                         info.audioTrack.channels);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_AUDIO_CODEC_NAME,
                                         info.audioTrack.codecName.c_str());
    }
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVExtractor_GetFrameByTime(MediaSlim_AVExtractor *extractor , int32_t *timeMs,
                                                         Surface_buffer **frame)
{
    (void)extractor;
    (void)timeMs;
    if (frame != nullptr) {
        *frame = nullptr;
    }
    return MEDIA_SLIM_AVERR_UNSUPPORTED_CAPABILITY;
}

MediaSlimErrorCode MediaSlim_AVExtractor_Reset(MediaSlim_AVExtractor *extractor)
{
    if (extractor == nullptr || extractor->impl == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    OH_AVErrCode ret = OH_AVExtractorLite_Reset(extractor->impl);
    if (ret == AV_ERR_OK) {
        extractor->uri.clear();
    }
    MEDIA_LOGI("[MDK-0714] slim extractor reset ret=%d", static_cast<int>(ret));
    return MapOhError(ret);
}

MediaSlimErrorCode MediaSlim_AVExtractor_Release(MediaSlim_AVExtractor *extractor)
{
    if (extractor == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    MEDIA_LOGI("[MDK-0713] slim extractor releases");
    if (extractor->impl != nullptr) {
        (void)OH_AVExtractorLite_Destroy(extractor->impl);
        extractor->impl = nullptr;
    }
    delete extractor;
    return MEDIA_SLIM_AVERR_OK;
}

} //extern "C" 
