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

#ifndef MEDIA_SLIM_COMMON_H
#define MEDIA_SLIM_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MEDIA_SLIM_API
#define MEDIA_SLIM_API
#endif

typedef enum MediaSlimErrorCode {
    MEDIA_SLIM_AVERR_OK = 0,
    MEDIA_SLIM_AVERR_INVALID_PARAM = 37100001,
    MEDIA_SLIM_AVERR_SESSION_NOT_EXIST = 37100002,
    MEDIA_SLIM_AVERR_SERVICE_ABNORMAL = 37100003,
    MEDIA_SLIM_AVERR_ILLEGAL_STATE = 37100004,
    MEDIA_SLIM_AVERR_UNSUPPORTED_CAPABILITY = 37100005,
    MEDIA_SLIM_AVERR_OPERATION_TIMEOUT = 37100006,
    MEDIA_SLIM_AVERR_ASSET_NOT_FOUND = 37100101,
    MEDIA_SLIM_AVERR_NETWORK_FAILED = 37100102,
    MEDIA_SLIM_AVERR_ASSET_ACCESS_DENIED = 37100103,
    MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT = 5400104
} MediaSlimErrorCode;

MEDIA_SLIM_API const char *MediaSlim_GetErrorCodeString(MediaSlimErrorCode code);

typedef struct MediaSlimResolution {
    int32_t width;
    int32_t height;
} MediaSlimResolution;

#define MEDIA_SLIM_KEY_MIME_TYPE         "mime_type"
#define MEDIA_SLIM_KEY_MEDIA_DURATION    "media_duration"
#define MEDIA_SLIM_KEY_CREATION_DATE     "creation_date"
#define MEDIA_SLIM_KEY_CREATION_LOCATION "creation_location"
#define MEDIA_SLIM_KEY_VIDEO_RESOLUTION  "video_resolution"
#define MEDIA_SLIM_KEY_VIDEO_ROTATION    "video_rotation"
#define MEDIA_SLIM_KEY_BITRATE           "bitrate"
#define MEDIA_SLIM_KEY_VIDEO_FRAME_RATE  "video_frame_rate"
#define MEDIA_SLIM_KEY_VIDEO_CODEC_NAME  "video_codec_name"
#define MEDIA_SLIM_KEY_AUDIO_SAMPLE_RATE "audio_sample_rate"
#define MEDIA_SLIM_KEY_AUDIO_CHANNELS    "audio_channels"
#define MEDIA_SLIM_KEY_AUDIO_CODEC_NAME  "audio_codec_name"

typedef void (*MediaSlimStringCallback)(MediaSlimErrorCode result, const char *value, void *userData);

typedef void (*MediaSlimBoolCallback)(bool value, void *userData);
typedef void (*MediaSlim_ErrorCallback)(MediaSlimErrorCode code, const char *message, void *userData);

#ifdef __cplusplus
}
#endif
#endif // MEDIA_SLIM_COMMON_H
