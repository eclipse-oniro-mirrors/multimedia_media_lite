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

#ifndef OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_INFO_H
#define OHOS_MEDIA_MEDIAKIT_INTERFACES_INNERKITS_MEDIA_INFO_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace Media {

// Extraction mode of an AVExtractor instance.
// META_ONLY reads container metadata only; META_AND_THUMBNAIL also decodes one frame.
enum class ExtractMode : int32_t {
    META_ONLY          = 0,
    META_AND_THUMBNAIL = 1,
};

// Media track type.
enum class CodecType : int32_t {
    CODEC_TYPE_UNKNOWN = 0,
    CODEC_TYPE_VIDEO   = 1,
    CODEC_TYPE_AUDIO   = 2,
};

// Per-track media attributes.
// Video-only fields (width/height/fps) and audio-only fields
// (sampleRate/channels) are meaningful only for the matching codecType.
struct TrackInfo {
    CodecType codecType  = CodecType::CODEC_TYPE_UNKNOWN; // Track type
    std::string codecName;                                // Codec name, e.g. "h264" / "aac" / "mp3"
    int32_t width        = 0;                             // Video width in pixels, video tracks only
    int32_t height       = 0;                             // Video height in pixels, video tracks only
    int32_t fps          = 0;                             // Video frame rate, video tracks only
    int32_t sampleRate   = 0;                             // Audio sample rate in Hz, audio tracks only
    int32_t channels     = 0;                             // Audio channel count, audio tracks only
};

// Basic media attributes returned by GetMediaInfo.
struct MediaInfo {
    std::string format    = "";  // Container format, e.g. "mov,mp4,m4a,3gp,3g2,mj2" / "mp3" / "ogg"
    int64_t duration      = -1;  // Duration in ms, -1 if unknown
    int64_t bitrate       = -1;  // Average bitrate in bps, -1 if unknown
    int64_t fileSize      = -1;  // File size in bytes, -1 if unknown
    TrackInfo videoTrack {};     // Video track; CODEC_TYPE_UNKNOWN means no video track
    TrackInfo audioTrack {};     // Audio track; CODEC_TYPE_UNKNOWN means no audio track
};

// Feature-level error codes (540010x domain).
// Framework-level MSERR_* (negative) values are still used for instance management.
enum class MediaInfoErrCode : int32_t {
    ERR_OK                    = 0,
    ERR_FILE_OPEN_FAILED      = 5400101, // File missing, no permission, or open failed
    ERR_FORMAT_NOT_SUPPORTED  = 5400102, // Container format not recognized
    ERR_FILE_CORRUPTED        = 5400103, // Bitstream or container structure corrupted
    ERR_NO_MEMORY             = 5400104, // Memory allocation failed
    ERR_INSTANCE_BUSY         = 5400105, // Single-instance conflict
    ERR_INVALID_PARAMETER     = 5400106, // Invalid parameter (empty path, wrong mode, etc.)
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
