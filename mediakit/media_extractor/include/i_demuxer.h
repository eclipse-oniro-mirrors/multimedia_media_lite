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

#ifndef OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_I_DEMUXER_H
#define OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_I_DEMUXER_H

#include "media_data_types.h"

#include <memory>
#include <string>

namespace OHOS {
namespace Media {

// Demuxer capability abstraction (SR20260920846006 4.1.2). Shared by the
// meta-info scenario (SR20260920846441) and the thumbnail scenario; the
// thumbnail scenario additionally uses ReadKeyFrameSample().
class IDemuxer {
public:
    virtual ~IDemuxer() = default;
    virtual int32_t Open(const std::string& filePath) = 0;
    virtual int32_t GetMediaInfo(DemuxMediaInfo& info) = 0;
    virtual int32_t ReadKeyFrameSample(int64_t timePointMs, Sample& sample) = 0;
    virtual void Close() = 0;
};

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIakit_MEDIA_EXTRACTOR_I_DEMUXER_H
