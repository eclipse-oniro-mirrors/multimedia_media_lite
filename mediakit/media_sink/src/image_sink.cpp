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

#include "image_sink.h"

#include "media_errors.h"
#include "media_log.h"

#include <memory>
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"

namespace OHOS {
namespace Media {

namespace {
// Maps the internal YuvFormat to GraphicFrameFormat (NV12 semantics,
// consistent with the consumer side).
enum GraphicFrameFormat ToGraphicFrameFormat(YuvFormat format)
{
    switch (format) {
        case YuvFormat::YUV420SP_NV12:
            return GRAPHIC_FRAME_FORMAT_NV12;
        default:
            return GRAPHIC_FRAME_FORMAT_NONE;
    }
}

// SurfaceBuffer external-memory release callback (graphic_frame.h contract).
// 'context' owns a heap copy of the frame owner shared_ptr; deleting it here
// drops that reference. The frame memory itself stays owned by the
// AVExtractor session.
struct FrameOwnerCtx {
    std::shared_ptr<void> owner;
};

void ReleaseFrameOwner(const GraphicFrame* frame, void* context)
{
    (void)frame;
    delete static_cast<FrameOwnerCtx*>(context);
}

// Validates a decoded YUV view (dimensions/format/pointers/physical address).
static int32_t ValidateYuvView(const YuvBuffer& yuv)
{
    // Reject oversized resolutions early: the GraphicFrame chunk descriptor
    // stores size/stride in 32-bit fields, so dimensions beyond this limit
    // would overflow when the frame is packed below.
    constexpr int32_t MAX_DIMENSION = 32767;
    if (yuv.width <= 0 || yuv.height <= 0 || yuv.stride < yuv.width ||
        yuv.width > MAX_DIMENSION || yuv.height > MAX_DIMENSION) {
        return MSERR_INVALID_PARAM;
    }
    if (yuv.pixelFormat != YuvFormat::YUV420SP_NV12) {
        MEDIA_LOGE("[MDK-0220] unsupported yuv format=%d", static_cast<int32_t>(yuv.pixelFormat));
        return MSERR_FORMAT_NOT_SUPPORTED;
    }
    if (yuv.yPlane == nullptr || yuv.uvPlane == nullptr || yuv.owner == nullptr ||
        yuv.phyAddr == 0) {
        MEDIA_LOGE("[MDK-0221] yuv buffer view invalid");
        return MSERR_INVALID_PARAM;
    }
    return MSERR_OK;
}

// Wraps the decoded YUV frame into the caller-created SurfaceBuffer via a
// single GraphicFrame chunk, without copying pixels. Returns MSERR_OK on
// success.
static int32_t SetDecodedFrame(const YuvBuffer& yuv, SurfaceBuffer* surfaceBuffer)
{
    // YUV420SP single-chunk layout: Y plane starts at offset 0, UV follows at
    // the decoder-reported uvOffset (stride*height only when the Y plane is
    // not row-aligned). Chunk size encodes the real UV offset so downstream
    // consumers can recover it: uvOffset = size - stride*ceil(height/2).
    const uint64_t stride = static_cast<uint64_t>(yuv.stride);
    const uint64_t uvHeight = (static_cast<uint64_t>(yuv.height) + 1) / 2;
    const uint64_t uvSize = stride * uvHeight;
    uint64_t uvOffset = yuv.uvOffset > 0 ? static_cast<uint64_t>(yuv.uvOffset)
                                         : stride * static_cast<uint64_t>(yuv.height);
    if (uvOffset < stride * static_cast<uint64_t>(yuv.height)) {
        MEDIA_LOGE("[MDK-0221] uv offset %llu smaller than Y plane %llu",
                   static_cast<unsigned long long>(uvOffset),
                   static_cast<unsigned long long>(stride * static_cast<uint64_t>(yuv.height)));
        return MSERR_INVALID_PARAM;
    }
    const uint64_t frameBytes = uvOffset + uvSize;
    if (frameBytes == 0 || frameBytes > UINT32_MAX) {
        MEDIA_LOGE("[MDK-0221] frame size overflow %llu",
                   static_cast<unsigned long long>(frameBytes));
        return MSERR_INVALID_PARAM;
    }

    auto* ownerCopy = new (std::nothrow) FrameOwnerCtx{yuv.owner};
    if (ownerCopy == nullptr) {
        MEDIA_LOGE("[MDK-0221] owner copy alloc fail");
        return MSERR_NO_MEMORY;
    }

    GraphicFrame frame = GraphicFrame();
    frame.format = ToGraphicFrameFormat(yuv.pixelFormat);
    frame.width = static_cast<uint32_t>(yuv.width);
    frame.height = static_cast<uint32_t>(yuv.height);
    frame.chunkCount = 1; // Contiguous Y/UV planes: single chunk, UV derived from offset
    frame.chunks[0].virAddr = const_cast<uint8_t*>(yuv.yPlane);
    frame.chunks[0].phyAddr = yuv.phyAddr;
    frame.chunks[0].size = static_cast<uint32_t>(frameBytes);
    frame.chunks[0].stride = static_cast<uint32_t>(yuv.stride);
    frame.context = ownerCopy;
    if (surfaceBuffer->SetFrame(frame) != 0) {
        MEDIA_LOGE("[MDK-0221] set frame fail");
        delete ownerCopy;
        return MSERR_INVALID_PARAM;
    }
    return MSERR_OK;
}
} // namespace

int32_t ImageSink::ToSurfaceBuffer(const YuvBuffer& yuv, SurfaceBuffer*& outSurfaceBuffer)
{
    outSurfaceBuffer = nullptr;
    int32_t ret = ValidateYuvView(yuv);
    if (ret != MSERR_OK) {
        return ret;
    }

    SurfaceBuffer* surfaceBuffer = SurfaceBuffer::CreateSurfaceBuffer(ReleaseFrameOwner);
    if (surfaceBuffer == nullptr) {
        MEDIA_LOGE("[MDK-0221] create surface buffer fail");
        return MSERR_NO_MEMORY;
    }

    ret = SetDecodedFrame(yuv, surfaceBuffer);
    if (ret != MSERR_OK) {
        (void)SurfaceBuffer::DestroySurfaceBuffer(surfaceBuffer);
        return ret;
    }

    outSurfaceBuffer = surfaceBuffer;
    MEDIA_LOGI("[MDK-0222] frame surface buffer ready");
    return MSERR_OK;
}

} // namespace Media
} // namespace OHOS
