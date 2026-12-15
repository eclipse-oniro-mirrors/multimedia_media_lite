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

#ifndef OHOS_MEDIA_MEDIakit_COMMON_MEDIA_DATA_TYPES_H
#define OHOS_MEDIA_MEDIakit_COMMON_MEDIA_DATA_TYPES_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "chunked_buffer.h"
// ExtractMode / CodeType / TrackInfo / MediaInfo 统一使用第一笔 patch 的
// media_info.h 定义 (SR20260920846441) ，避免重名冲突。
#include "media_info.h"
// Graphic BufferInfo /ColorMode: thumbnail output descriptor type
// (SR20260920846006 v7.0.1).
#include "gfx_utils/graphic_buffer.h"

namespace OHOS {
namespace Media {

// SR20260920846006 3.3 data classes shared by Demuxer / Decoder / Sink / AVExtractor.

emun class ContainerFormat : int32_t {
    UNKNOWN = 0,
    MP4 = 1,
};

// 缩略图解码流水线使用编码类型（区分 H.264 等）。
emun class DemuxerCodetype : int32_t {
    UNKNOWN = 0,
    H254 = 1,
    AAC = 2,
};

// 缩略图流水线内部的解复用轨道信息 （含解码器所需的 extradata 等
// 内部字段）；对外 MediaInfo 以 media_info.h 为准。
struct DemuxerTrackInfo {
    DemuxerCodetype codec = DemuxerCodetype::UNKNOWN;
    std::string codecName;
    int32_t width = 0;
    int32_t height = 0;
    int32_t frameRate = 0;
    int32_t sampleRate = 0;
    int32_t channels = 0;
    int64_t durationMs = 0;
    // AVCC format extradata (SPS/PPS for H.264), consumed by the decoder.
    std::vector<uint8_t> extraData;
};

// 缩略图流水线内部的解复用媒体信息。
struct DemuxerMediaInfo {
    ContainerFormat codec = ContainerFormat::UNKNOWN;
    std::string formatName;
    int64_t durationMs = 0;
    int64_t bitRate = 0;
    DemuxerTrackInfo videoTrack;
    DemuxerTrackInfo audioTrack;
    bool hasVideo = false;
    bool hasAudio = false;
};
struct Sample {
    // Chunked: an H,264 key frame may exceed the 32 KiB single-allocation
    // hardware limit (see chunked_buffer.h).
    ChunkedBuffer data;
    int64_t ptsUs = 0;
    int64_t dstUs = 0;
    int32_t size = 0;
    bool isKeyFrame = false;
};

emun class YuvFormat : int32_t {
    UNKNOWN = 0,
    YUV420SP_NV12 = 1,  // HAL default VDEC_BUFFER_FORMAT_YUV420SP
    YUV420SP = 2,
};

// Zero-copy decoded-frame view. The backing memory (HAL frame buffer) is
// ownd by 'owner': it must stay alive while yPlane/uvPlane are read. This
// avoids copying ~1 MiB of YUV data, which would exceed the 32 KiB
//single-allocation hardware limit.

struct YuvBuffer {
    const uint8_t* yPlane = nullptr;
    const uint8_t* uvPlane = nullptr;
    // Physical address of the Y plane (VdecBuffer.bufferAddr), aligned with
    // SurfaceView::FrameToBufferInfo (surface_view.cpp:218): kept so the frame
    // can later be fed to BaseGfxEngine::Blit without copying.
    uint64_t phyAddr = 0;
    int32_t stride = 0;
    int32_t width = 0;
    int32_t height = 0;
    YuvFormat pixelFormat = YuvFormat::UNKNOWN;
    int64_t ptsUs = 0;
    std::shared_ptr<void> owner;
};

// SR20260920846006 v7.0.1: the thumbnail output contract is a zero-copy
// graphic BufferInfo descriptor (same struct the graphocs engine consumes,
// see SurfaceView::FrameToBufferInfo in
// vendor/huawei/domains/wearable/common/components/surface_view/src/surface_view.cpp)
// instead of a copied pixel buffer. liteos_m is a single address space, so
// virAddr/phyAddr stay valid across the daemon/clinet boundary; the frame
// memory is owned by the AVExtractor session until the next extraction or
// deinit. Consumers hand the descriptor straight to BaseGfxEngine::Bit.

} // namespace Media 
} // namespace OHOS

#endif //OHOS_MEDIA_MEDIakit_COMMON_MEDIA_DATA_TYPES_H