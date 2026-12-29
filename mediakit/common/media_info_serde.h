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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_INFO_SERDE_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_INFO_SERDE_H

#include "media_info.h"

#include <cstdint>
#include <vector>

namespace OHOS {
namespace Media {

// Little-endian wire serialization of MediaInfo, shared by client and server.
// Layout: format(u16 len + bytes), duration(i64), bitrate(i64), fileSize(i64),
// then videoTrack and audioTrack, each as codecType(i32),
// codecName(u16 len + bytes), width/height/fps/sampleRate/channels (i32 each).

// Returns false on over-long or invalid input.
bool SerializeMediaInfo(const MediaInfo& info, std::vector<uint8_t>& out);
bool DeserializeMediaInfo(const uint8_t* data, size_t len, MediaInfo& out);

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_COMMON_MEDIA_INFO_SERDE_H
