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

#ifndef OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_IMAGE_SINK_H
#define OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_IMAGE_SINK_H

#include "i_image_sink.h"

namespace OHOS {
namespace Media {

// Wraps a decoded YUV420SP (NV12) frame into a SurfaceBuffer without
// copying pixel data. The frame memory is owned by the AVExtractor session
// until the next extraction or deinit; the returned SurfaceBuffer keeps an
// owner reference that is released on DestroySurfaceBuffer.
class ImageSink : public IImageSink {
public:
    ImageSink() = default;
    ~ImageSink() override = default;

    int32_t ToSurfaceBuffer(const YuvBuffer& yuv, SurfaceBuffer*& outSurfaceBuffer) override;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_IMAGE_SINK_H
