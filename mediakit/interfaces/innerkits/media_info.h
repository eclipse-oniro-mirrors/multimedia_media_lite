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

#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_INFO_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_INFO_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace Media {

enum class ExtractMode : int32_t {
    META_ONLY = 0,
    META_AND_THUMBNAIL = 1,
};

enum class CodecType : int32_t {
    CODEC_TYPE_UNKNOWN = 0,
    CODEC_TYPE_VIDEO = 1,
    CODEC_TYPE_AUDIO = 1,
};

struct TrackInfo {
    CodecType codecType = CodecType::CODEC_TYPE_UNKNOWN;
    std::string codecName;
    int32_t width = 0;
    int32_t height = 0;
    int32_t fps = 0;
    int32_t sampleRate = 0;
    int32_t channels = 0;
};
struct MediaInfo {
    std::string format;
    int64_t duration = -1;
    int64_t bitrate = -1;
    int64_t fileSize = -1;
    TrackInfo videoTrack;
    TrackInfo audioTrack;
};

enum class MediaInfoErrCode : int32_t {
    ERR_OK                    = 0,
    ERR_FILE_OPEN_FAILED      = 5400101,
    ERR_FORMAT_NOT_SUPPORTED  = 5400102,
    ERR_FILE_CORRUPTED        = 5400103,
    ERR_NO_MEMORY             = 5400104,
    ERR_INSTANCE_BUSY         = 5400105,
    ERR_INVALID_PARAMETER     = 5400106,
};

constexpr int32_t ERR_OK                   = static_cast<int32_t>(MediaInfoErrCode::ERR_OK);
constexpr int32_t ERR_FILE_OPEN_FAILED     = static_cast<int32_t>(MediaInfoErrCode::ERR_FILE_OPEN_FAILED);
constexpr int32_t ERR_FORMAT_NOT_SUPPORTED = static_cast<int32_t>(MediaInfoErrCode::ERR_FORMAT_NOT_SUPPORTED);
constexpr int32_t ERR_FILE_CORRUPTED       = static_cast<int32_t>(MediaInfoErrCode::ERR_FILE_CORRUPTED);
constexpr int32_t ERR_NO_MEMORY            = static_cast<int32_t>(MediaInfoErrCode::ERR_NO_MEMORY);
constexpr int32_t ERR_INSTANCE_BUSY        = static_cast<int32_t>(MediaInfoErrCode::ERR_INSTANCE_BUSY);
constexpr int32_t ERR_INVALID_PARAMETER    = static_cast<int32_t>(MediaInfoErrCode::ERR_INVALID_PARAMETER);

} // namespace Media
} // namespace OHOS
#endif // OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_INFO_H
