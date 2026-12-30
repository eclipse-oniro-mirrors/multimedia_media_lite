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

#ifndef OHOS_MEDIA_MEDIAKIT_MEDIA_DECODER_VIDEO_DECODER_HAL_H
#define OHOS_MEDIA_MEDIAKIT_MEDIA_DECODER_VIDEO_DECODER_HAL_H

#include "i_decoder.h"

namespace OHOS {
namespace Media {

// H.264 hardware decoder adapter on top of the vendor vdec HAL
// (video_hal_api.h / video_hal_buffer_api.h), following the HAL request/push/
// acquire/release pairing.
class VideoDecoderHal : public IDecoder {
public:
    VideoDecoderHal() = default;
    ~VideoDecoderHal() override;
    VideoDecoderHal(const VideoDecoderHal&) = delete;
    VideoDecoderHal& operator=(const VideoDecoderHal&) = delete;
    VideoDecoderHal(VideoDecoderHal&&) = delete;
    VideoDecoderHal& operator=(VideoDecoderHal&&) = delete;

    int32_t Init(DemuxCodecType codec, int32_t width, int32_t height, int32_t frameRate) override;
    int32_t Decode(const Sample& sample, YuvBuffer& output) override;
    void Release() override;

private:
    uint32_t handle_ = 0;
    int32_t width_ = 0;
    int32_t height_ = 0;
    bool inited_ = false;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_MEDIA_DECODER_VIDEO_DECODER_HAL_H
