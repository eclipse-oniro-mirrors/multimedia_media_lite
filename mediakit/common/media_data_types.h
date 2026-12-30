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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_DATA_TYPES_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_DATA_TYPES_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "chunked_buffer.h"
// Reuses ExtractMode/CodecType/TrackInfo/MediaInfo from media_info.h
// to avoid name clashes.
#include "media_info.h"
// Graphic BufferInfo/ColorMode: thumbnail output descriptor type
#include "gfx_utils/graphic_buffer.h"

namespace OHOS {
namespace Media {

enum class ContainerFormat : int32_t {
    UNKNOWN = 0,
    MP4 = 1,
};

// Codec type used by the thumbnail decode pipeline (e.g. H.264).
enum class DemuxCodecType : int32_t {
    UNKNOWN = 0,
    H264 = 1,
    AAC = 2,
};

// Internal demux track info for the thumbnail pipeline (with decoder
// extradata); the public MediaInfo lives in media_info.h.
struct DemuxTrackInfo {
    DemuxCodetype codec = DemuxCodetype::UNKNOWN;
    std::string codecName;
    int32_t width        = 0;
    int32_t height       = 0;
    int32_t frameRate    = 0;
    int32_t sampleRate   = 0;
    int32_t channels     = 0;
    int64_t durationMs   = 0;
    // AVCC format extradata (SPS/PPS for H.264), consumed by the decoder.
    std::vector<uint8_t> extraData;
};

// Internal demux media info for the thumbnail pipeline.
struct DemuxMediaInfo {
    ContainerFormat codec = ContainerFormat::UNKNOWN;
    std::string formatName;
    int64_t durationMs     = 0;
    int64_t bitRate        = 0;
    DemuxTrackInfo videoTrack;
    DemuxTrackInfo audioTrack;
    bool hasVideo          = false;
    bool hasAudio          = false;
};
struct Sample {
    // Chunked: an H,264 key frame may exceed the 32 KiB single-allocation
    // hardware limit (see chunked_buffer.h).
    ChunkedBuffer data;
    int64_t ptsUs   = 0;
    int64_t dtsUs   = 0;
    int32_t size    = 0;
    bool isKeyFrame = false;
};

enum class YuvFormat : int32_t {
    UNKNOWN = 0,
    YUV420SP_NV12 = 1,  // HAL default VDEC_BUFFER_FORMAT_YUV420SP
    YUV420P = 2,
};

// Zero-copy decoded-frame view. The backing memory (HAL frame buffer) is
// owned by 'owner': it must stay alive while yPlane/uvPlane are read.
struct YuvBuffer {
    const uint8_t* yPlane  = nullptr;
    const uint8_t* uvPlane = nullptr;
    // Byte offset from yPlane to uvPlane. The decoder Y plane is row-aligned,
    // so this can be larger than stride*height (HAL second-plane offset).
    int32_t uvOffset       = 0;
    uint64_t phyAddr       = 0;
    int32_t stride         = 0;
    int32_t width          = 0;
    int32_t height         = 0;
    YuvFormat pixelFormat  = YuvFormat::UNKNOWN;
    int64_t ptsUs          = 0;
    std::shared_ptr<void> owner;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_DATA_TYPES_H
