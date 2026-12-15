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

bool SerializeMediaInfo(const MediaInfo& info, std::vector<uint8_t>& out);
bool DeserializeMediaInfo(const uint8_t* data, size_t len, MediaInfo& out);

}
}

#endif