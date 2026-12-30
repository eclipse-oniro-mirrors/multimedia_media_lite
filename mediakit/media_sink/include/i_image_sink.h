/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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

#ifndef OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_I_IMAGE_SINK_H
#define OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_I_IMAGE_SINK_H

#include "media_data_types.h"

namespace OHOS {
class SurfaceBuffer;

namespace Media {

// Image output capability abstraction.
class IImageSink {
public:
    virtual ~IImageSink() = default;
    // Wraps the decoded frame into a SurfaceBuffer (zero-copy) and returns
    // it via outSurfaceBuffer. The caller must DestroySurfaceBuffer when done.
    virtual int32_t ToSurfaceBuffer(const YuvBuffer& yuv, SurfaceBuffer*& outSurfaceBuffer) = 0;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_MEDIA_SINK_I_IMAGE_SINK_H
