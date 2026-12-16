/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License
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

#ifndef OHOS_MEDIA_AV_EXTRACTOR_LITE_H
#define OHOS_MEDIA_AV_EXTRACTOR_LITE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum OH_AVErrCode {
    AV_ERR_OK = 0,
    AV_ERR_NO_MEMORY = 1,
    AV_ERR_INVALID_VAL = 2,
    AV_ERR_UNSUPPORTED = 3,
    AV_ERR_IO = 4,
    AV_ERR_UNKNOWN = 5,
} OH_AVErrCode;

typedef enum OH_AVMetadataItemKey {
    AVMetadataItem_CommonMIMETypeKey = 0x0001,
    AVMetadataItem_CommonMediaDurationKey = 0x0002,
    AVMetadataItem_CommonCreationDateKey = 0x0003,
    AVMetadataItem_CommonCreationLocationKey = 0x0004,
    AVMetadataItem_CommonBitrateKey = 0x0005,
    AVMetadataItem_VideoResolutionKey = 0x0100,
    AVMetadataItem_VideoRotationKey = 0x0101,
    AVMetadataItem_VideoFrameRateKey = 0x0102,
    AVMetadataItem_VideoCodecNameKey = 0x0103,
    AVMetadataItem_AudioSampleRateKey = 0x0200,
    AVMetadataItem_AudioChannelsKey = 0x0201,
    AVMetadataItem_AudioCodecNameKey = 0x0202,
} OH_AVMetadataItemKey;

typedef struct OH_AVResolution {
    int32_t width;
    int32_t height;
} OH_AVResolution;

typedef struct OH_AVExtractor OH_AVExtractor;
typedef struct OH_AVFormat OH_AVFormat;
typedef struct OH_PixelMapNative OH_PixelMapNative;

OH_AVExtractor* OH_AVExtractorLite_Create(void);
OH_AVExtractor* OH_AVExtractorLite_Destroy(OH_AVExtractor* extractor);
OH_AVErrCode OH_AVExtractorLite_SetSource(OH_AVExtractor* extractor, const char* url);
OH_AVErrCode OH_AVExtractorLite_Reset(OH_AVExtractor* extractor);

OH_AVErrCode OH_AVExtractorLite_GetMediaBaseInfo(OH_AVExtractor* extractor, OH_AVFormat* avMetadata);
OH_AVErrCode OH_AVExtractorLite_GetFrameByTime(OH_AVExtractor* extractor, int32_t timeMs,
                                                OH_PixelMapNative** pixelMap);

OH_AVFormat* OH_AVFormat_Create(void);
void OH_AVFormat_Destroy(OH_AVFormat* format);
bool OH_AVFormat_SetStringValue(OH_AVFormat* format, uint32_t key, const char* value);
bool OH_AVFormat_SetInt64Value(OH_AVFormat* format, uint32_t key, int64_t value);
bool OH_AVFormat_GetStringValue(const OH_AVFormat* format, uint32_t key, const char** value);
bool OH_AVFormat_GetInt64Value(const OH_AVFormat* format, uint32_t key, int64_t* value);
bool OH_AVFormat_SetResolutionValue(OH_AVFormat* format, uint32_t key, OH_AVResolution value);
bool OH_AVFormat_GetResolutionValue(const OH_AVFormat* format, uint32_t key, OH_AVResolution* value);

#ifdef __cplusplus
}
#endif

#endif
