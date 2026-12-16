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

namespace OHOS {
namespace Media {

int32_t ImageSink::ToBufferInfo(const YuvBuffer& yuv, BufferInfo& bufferInfo)
{
    // int16_t/uint16_t BufferInfo fields would truncate or wrap around for
    // oversized resolutions, so reject anything beyond the field limits.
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

    bufferInfo = BufferInfo{};
    bufferInfo.rect = {0, 0, static_cast<int16_t>(yuv.width - 1), static_cast<int16_t>(yuv.height - 1)};
    bufferInfo.width = static_cast<uint16_t>(yuv.width);
    bufferInfo.height = static_cast<uint16_t>(yuv.height);
    bufferInfo.stride = static_cast<uint32_t>(yuv.stride);
    bufferInfo.mode = ColorMode::YUV420SP;
    // liteos_m 32-bit platform: the physical address fits in uintptr_t and
    // goes through the same reinterpret_cast as FrameToBufferInfo.
    bufferInfo.phyAddr = reinterpret_cast<void*>(static_cast<uintptr_t>(yuv.phyAddr));
    bufferInfo.virAddr = const_cast<uint8_t*>(yuv.yPlane);
    bufferInfo.compressMode = COMPRESS_MODE_NONE;
    bufferInfo.attr = nullptr;
    if (yuv.uvPlane > yuv.yPlane) {
        bufferInfo.offset = static_cast<uint32_t>(yuv.uvPlane - yuv.yPlane);
    } else {
        bufferInfo.offset = bufferInfo.stride * bufferInfo.height;
    }

    MEDIA_LOGI("[MDK-0222] frame bufferinfo ready, %ux%u stride=%u", bufferInfo.width,
               bufferInfo.height, bufferInfo.stride);
    return MSERR_OK;
}

} // namespace Media
} // namespace OHOS
