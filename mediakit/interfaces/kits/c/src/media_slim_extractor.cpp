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

// Implementation of the C interfaces media_slim_common / media_slim_format /
// media_slim_avextractor, reusing MediaBrowserInnerApi for metadata extraction.

#include "media_slim_avextractor.h"
#include "media_data_types.h" // Common media types: ExtractMode, MediaInfo, etc.
#include "media_errors.h"
#include "media_log.h"
#include "media_service.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <vector>

using OHOS::Media::CodecType;
using OHOS::Media::ExtractMode;
using OHOS::Media::InstanceType;
using OHOS::Media::MediaBrowserInnerApi;
using OHOS::Media::MediaInfo;
using OHOS::Media::MediaServiceClient;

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

MediaSlimErrorCode MapMediaInfoError(int32_t ret)
{
    switch (ret) {
        case OHOS::Media::ERR_OK:
            return MEDIA_SLIM_AVERR_OK;
        case OHOS::Media::ERR_FILE_OPEN_FAILED:
            return MEDIA_SLIM_AVERR_RESOURCE_NOT_FOUND;
        case OHOS::Media::ERR_FORMAT_NOT_SUPPORTED:
            return MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT;
        case OHOS::Media::ERR_FILE_CORRUPTED:
            return MEDIA_SLIM_AVERR_DECOMPOSITOR_FAILED;
        case OHOS::Media::ERR_NO_MEMORY:
            return MEDIA_SLIM_AVERR_NO_MEMORY;
        case OHOS::Media::ERR_INSTANCE_BUSY:
            return MEDIA_SLIM_AVERR_ILLEGAL_STATE;
        case OHOS::Media::ERR_INVALID_PARAMETER:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
        default:
            return MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR;
    }
}

} // namespace

struct MediaSlim_Format {
    std::map<std::string, FormatValue> items;
};

struct MediaSlim_AVExtractor {
    std::string url;
    // Thumbnail session for GetFrameByTime; released on Reset/Release.
    int32_t thumbnailInstanceId = -1;
};

namespace {

void ReleaseThumbnailSession(MediaSlim_AVExtractor *extractor)
{
    if (extractor->thumbnailInstanceId >= 0) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(extractor->thumbnailInstanceId);
        extractor->thumbnailInstanceId = -1;
    }
}

// Ensures the thumbnail session is ready, creating the AV_EXTRACTOR instance on demand.
MediaSlimErrorCode EnsureThumbnailSession(MediaSlim_AVExtractor *extractor)
{
    if (extractor->thumbnailInstanceId >= 0) {
        return MEDIA_SLIM_AVERR_OK;
    }
    int32_t instanceId = -1;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, instanceId);
    if (ret != OHOS::Media::MSERR_OK) {
        MEDIA_LOGE("[MDK-0715] create extractor instance fail ret=%d", ret);
        return MapMediaInfoError(ret);
    }
    ret = MediaServiceClient::GetInstance().InitExtractor(instanceId, extractor->url,
                                                          ExtractMode::META_AND_THUMBNAIL);
    if (ret == OHOS::Media::MSERR_ALREADY_EXISTS) {
        ret = OHOS::Media::MSERR_OK; // Single-instance reuse semantics
    }
    if (ret != OHOS::Media::MSERR_OK) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
        return MapMediaInfoError(ret);
    }
    extractor->thumbnailInstanceId = instanceId;
    return MEDIA_SLIM_AVERR_OK;
}

} // namespace

extern "C" {

/* ============================ common ============================ */

struct MediaSlimErrorText {
    MediaSlimErrorCode code;
    const char *text;
};

static const MediaSlimErrorText g_mediaSlimErrorTexts[] = {
    {MEDIA_SLIM_AVERR_OK, "ok"},
    {MEDIA_SLIM_AVERR_INVALID_PARAM, "invalid parameter"},
    {MEDIA_SLIM_AVERR_SESSION_NOT_EXIST, "session not exist"},
    {MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR, "unspecified error"},
    {MEDIA_SLIM_AVERR_ILLEGAL_STATE, "illegal state"},
    {MEDIA_SLIM_AVERR_NO_MEMORY, "no memory"},
    {MEDIA_SLIM_AVERR_OPERATION_TIMEOUT, "operation timeout"},
    {MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT, "unsupported format"},
    {MEDIA_SLIM_AVERR_NETWORK_UNAVAILABLE, "network unavailable"},
    {MEDIA_SLIM_AVERR_NETWORK_CONNECTION_FAILED, "network connection failed"},
    {MEDIA_SLIM_AVERR_SECURE_CONNECTION_NEEDED, "secure connection needed"},
    {MEDIA_SLIM_AVERR_RESOURCE_NOT_FOUND, "resource not found"},
    {MEDIA_SLIM_AVERR_ASSET_ACCESS_DENIED, "asset access denied"},
    {MEDIA_SLIM_AVERR_NO_DISK, "no disk"},
    {MEDIA_SLIM_AVERR_DECOMPOSITOR_FAILED, "decompositor failed"},
    {MEDIA_SLIM_AVERR_COMPOSITOR_FAILED, "compositor failed"},
    {MEDIA_SLIM_AVERR_DECODER_NOT_FOUND, "decoder not found"},
    {MEDIA_SLIM_AVERR_DECODER_UNAVAILABLE, "decoder unavailable"},
    {MEDIA_SLIM_AVERR_DECODER_INIT_FAILED, "decoder init failed"},
    {MEDIA_SLIM_AVERR_DECODER_RUNTIME_FAILED, "decoder runtime failed"},
    {MEDIA_SLIM_AVERR_ENCODER_NOT_FOUND, "encoder not found"},
    {MEDIA_SLIM_AVERR_ENCODER_UNAVAILABLE, "encoder unavailable"},
    {MEDIA_SLIM_AVERR_ENCODER_INIT_FAILED, "encoder init failed"},
    {MEDIA_SLIM_AVERR_ENCODER_RUNTIME_FAILED, "encoder runtime failed"},
};

const char *MediaSlim_GetErrorCodeString(MediaSlimErrorCode code)
{
    for (const auto &entry : g_mediaSlimErrorTexts) {
        if (entry.code == code) {
            return entry.text;
        }
    }
    return "unknown";
}

MediaSlim_Format *MediaSlim_FormatCreate(void)
{
    return new (std::nothrow) MediaSlim_Format();
}

void MediaSlim_FormatDestroy(MediaSlim_Format *format)
{
    delete format;
}

bool MediaSlim_FormatSetInt32(MediaSlim_Format *format, const char *key, int32_t value)
{
    if (format == nullptr || key == nullptr) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::INT32;
    item.i32 = value;
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatSetInt64(MediaSlim_Format *format, const char *key, int64_t value)
{
    if (format == nullptr || key == nullptr) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::INT64;
    item.i64 = value;
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatSetDouble(MediaSlim_Format *format, const char *key, double value)
{
    if (format == nullptr || key == nullptr) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::DOUBLE;
    item.dbl = value;
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatSetString(MediaSlim_Format *format, const char *key, const char *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::STRING;
    item.str = value;
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatSetBuffer(MediaSlim_Format *format, const char *key, const void *data, size_t size)
{
    if (format == nullptr || key == nullptr || (data == nullptr && size != 0)) {
        return false;
    }
    constexpr size_t MAX_BUFFER_SIZE = 64 * 1024 * 1024;
    if (size > MAX_BUFFER_SIZE) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::BUFFER;
    if (data != nullptr && size != 0) {
        const uint8_t *begin = static_cast<const uint8_t *>(data);
        item.buffer.assign(begin, begin + size);
    }
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatSetRectSize(MediaSlim_Format *format, const char *key, uint32_t width, uint32_t height)
{
    if (format == nullptr || key == nullptr) {
        return false;
    }
    FormatValue item;
    item.type = FormatValue::Type::RESOLUTION;
    item.resolution = MediaSlimResolution { width, height };
    format->items[key] = item;
    return true;
}

bool MediaSlim_FormatGetInt32(const MediaSlim_Format *format, const char *key, int32_t *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::INT32) {
        return false;
    }
    *value = it->second.i32;
    return true;
}

bool MediaSlim_FormatGetInt64(const MediaSlim_Format *format, const char *key, int64_t *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::INT64) {
        return false;
    }
    *value = it->second.i64;
    return true;
}

bool MediaSlim_FormatGetDouble(const MediaSlim_Format *format, const char *key, double *value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::DOUBLE) {
        return false;
    }
    *value = it->second.dbl;
    return true;
}

bool MediaSlim_FormatGetString(const MediaSlim_Format *format, const char *key, const char **value)
{
    if (format == nullptr || key == nullptr || value == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::STRING) {
        return false;
    }
    *value = it->second.str.c_str();
    return true;
}

bool MediaSlim_FormatGetBuffer(const MediaSlim_Format *format, const char *key,
                               const void **data, size_t *size)
{
    if (format == nullptr || key == nullptr || data == nullptr || size == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::BUFFER) {
        return false;
    }
    *data = it->second.buffer.empty() ? nullptr : it->second.buffer.data();
    *size = it->second.buffer.size();
    return true;
}

bool MediaSlim_FormatGetMediaSlim_FormatGetRectSize(const MediaSlim_Format *format, const char *key,
                                                   uint32_t *width, uint32_t *height)
{
    if (format == nullptr || key == nullptr || width == nullptr || height == nullptr) {
        return false;
    }
    auto it = format->items.find(key);
    if (it == format->items.end() || it->second.type != FormatValue::Type::RESOLUTION) {
        return false;
    }
    *width = it->second.resolution.width;
    *height = it->second.resolution.height;
    return true;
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
        MEDIA_LOGE("[MDK-0710] slim extractor create fail");
        return nullptr;
    }
    MEDIA_LOGI("[MDK-0710] slim extractor create ok");
    return extractor;
}

MediaSlimErrorCode MediaSlim_AVExtractor_SetMediaSource(MediaSlim_AVExtractor *extractor, const char *url)
{
    if (extractor == nullptr || url == nullptr || *url == '\0') {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    extractor->url = url;
    MEDIA_LOGI("[MDK-0711] slim setMediaSource path=%s", extractor->url.c_str());
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVExtractor_GetMediaBaseInfo(MediaSlim_AVExtractor *extractor,
    MediaSlim_AVExtractor_MediaBaseInfoCallback callback, void *userData)
{
    if (extractor == nullptr || callback == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    if (extractor->url.empty()) {
        callback(MEDIA_SLIM_AVERR_ILLEGAL_STATE, nullptr, userData);
        return MEDIA_SLIM_AVERR_ILLEGAL_STATE;
    }
    MediaInfo info;
    int32_t ret = MediaBrowserInnerApi::GetMediaInfoSync(extractor->url, info);
    MediaSlimErrorCode err = MapMediaInfoError(ret);
    MEDIA_LOGI("[MDK-0712] slim getMediaBaseInfo ret=%d err=%d", ret, static_cast<int>(err));
    if (err != MEDIA_SLIM_AVERR_OK) {
        callback(err, nullptr, userData);
        return err;
    }
    MediaSlim_Format *data = MediaSlim_FormatCreate();
    if (data == nullptr) {
        callback(MEDIA_SLIM_AVERR_NO_MEMORY, nullptr, userData);
        return MEDIA_SLIM_AVERR_NO_MEMORY;
    }
    (void)MediaSlim_FormatSetString(data, MEDIA_SLIM_KEY_MIME_TYPE, info.format.c_str());
    (void)MediaSlim_FormatSetInt64(data, MEDIA_SLIM_KEY_MEDIA_DURATION, info.duration);
    (void)MediaSlim_FormatSetInt64(data, MEDIA_SLIM_KEY_MEDIA_BITRATE, info.bitrate);
    if (info.videoTrack.codecType == CodecType::CODEC_TYPE_VIDEO) {
        (void)MediaSlim_FormatSetRectSize(data, MEDIA_SLIM_KEY_VIDEO_RESOLUTION,
                                          info.videoTrack.width, info.videoTrack.height);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_VIDEO_WIDTH, info.videoTrack.width);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_VIDEO_HEIGHT, info.videoTrack.height);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_VIDEO_FRAME_RATE, info.videoTrack.fps);
        (void)MediaSlim_FormatSetString(data, MEDIA_SLIM_KEY_VIDEO_CODEC_NAME,
                                         info.videoTrack.codecName.c_str());
    }
    if (info.audioTrack.codecType == CodecType::CODEC_TYPE_AUDIO) {
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_AUDIO_SAMPLE_RATE, info.audioTrack.sampleRate);
        (void)MediaSlim_FormatSetInt32(data, MEDIA_SLIM_KEY_AUDIO_CHANNELS, info.audioTrack.channels);
        (void)MediaSlim_FormatSetString(data, MEDIA_SLIM_KEY_AUDIO_CODEC_NAME,
                                        info.audioTrack.codecName.c_str());
    }
    callback(MEDIA_SLIM_AVERR_OK, data, userData);
    MediaSlim_FormatDestroy(data);
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVExtractor_GetFrameByTime(MediaSlim_AVExtractor *extractor, int32_t timeMs,
    MediaSlim_AVExtractor_FrameInfoCallback callback, void *userData)
{
    if (extractor == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    if (callback == nullptr || extractor->url.empty()) {
        return MEDIA_SLIM_AVERR_ILLEGAL_STATE;
    }
    MEDIA_LOGI("[MDK-0717] slim getFrameByTime enter t=%dms path=%s", timeMs, extractor->url.c_str());

    MediaSlimErrorCode err = EnsureThumbnailSession(extractor);
    if (err != MEDIA_SLIM_AVERR_OK) {
        callback(err, nullptr, userData);
        return err;
    }

    OHOS::SurfaceBuffer *surfaceBuffer = nullptr;
    int32_t ret = MediaServiceClient::GetInstance().ExtractThumbnail(
        extractor->thumbnailInstanceId, static_cast<int64_t>(timeMs), surfaceBuffer);
    err = MapMediaInfoError(ret);
    if (err != MEDIA_SLIM_AVERR_OK) {
        MEDIA_LOGE("[MDK-0718] extract thumbnail fail ret=%d t=%d", ret, timeMs);
        callback(err, nullptr, userData);
        return err;
    }

    MEDIA_LOGI("[MDK-0719] slim getFrameByTime ok t=%dms", timeMs);
    callback(MEDIA_SLIM_AVERR_OK, surfaceBuffer, userData);
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_SurfaceBuffer_GetFrameDesc(Surface_Buffer *frame,
    uint32_t *width, uint32_t *height, uint32_t *stride, void **virAddr)
{
    if (frame == nullptr || width == nullptr || height == nullptr || stride == nullptr ||
        virAddr == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    GraphicFrame view = GraphicFrame();
    if (frame->GetFrame(view) != 0 || view.chunkCount < 1) {
        return MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR;
    }
    *width = view.width;
    *height = view.height;
    *stride = view.chunks[0].stride;
    *virAddr = view.chunks[0].virAddr;
    return MEDIA_SLIM_AVERR_OK;
}

void MediaSlim_SurfaceBuffer_Destroy(Surface_Buffer *frame)
{
    if (frame == nullptr) {
        return;
    }
    (void)OHOS::SurfaceBuffer::DestroySurfaceBuffer(frame);
}

MediaSlimErrorCode MediaSlim_AVExtractor_Reset(MediaSlim_AVExtractor *extractor)
{
    if (extractor == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    ReleaseThumbnailSession(extractor);
    extractor->url.clear();
    MEDIA_LOGI("[MDK-0714] slim extractor reset");
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVExtractor_Release(MediaSlim_AVExtractor *extractor)
{
    if (extractor == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    MEDIA_LOGI("[MDK-0713] slim extractor release");
    ReleaseThumbnailSession(extractor);
    delete extractor;
    return MEDIA_SLIM_AVERR_OK;
}

} // extern "C" 
