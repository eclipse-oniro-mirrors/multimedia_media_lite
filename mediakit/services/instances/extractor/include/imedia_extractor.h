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

#ifndef OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H
#define OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H

#include "media_info.h"

#include <memory>
#include <string>

namespace OHOS {
namespace Media {

// Metadata extractor abstraction for the lite media stack.
// The current implementation is FFmpeg-based; interface naming follows
// the spec (Open / GetMediaInfo / Close).
class IMediaExtractor {
public:
    virtual ~IMediaExtractor() = default;

    // Opens the file and parses the container header; returns a
    // MediaInfoErrCode (ERR_FILE_OPEN_FAILED / ERR_FORMAT_NOT_SUPPORTED /
    // ERR_FILE_CORRUPTED / ERR_NO_MEMORY / ERR_OK).
    virtual int32_t Open(const std::string& filePath) = 0;

    // Returns the parsed media info; call only after Open() succeeds.
    // Unknown fields use sentinels: duration/bitrate = -1,
    // codecType = CODEC_TYPE_UNKNOWN.
    virtual MediaInfo GetMediaInfo() = 0;

    // Releases the demux context and closes the file; safe to call repeatedly.
    virtual void Close() = 0;
};

// Factory selecting the configured demux engine at build time.
std::unique_ptr<IMediaExtractor> CreateMediaExtractor();

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_SERVICES_INSTANCES_EXTRACTOR_IMEDIA_EXTRACTOR_H
