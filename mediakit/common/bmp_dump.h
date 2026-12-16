/*
* Copyright (r) 2026 Huawei Device Co., Ltd.
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
*/

#ifndef OHOS_MEDIA_MEDIakit_COMMON_BMP_DUMP_H
#define OHOS_MEDIA_MEDIakit_COMMON_BMP_DUMP_H

#include <cstdint>
#include <cstdio>
#include "media_data_types.h"

#ifndef MEDIA_BMP_DUMP_LOG
#define MEDIA_BMP_DUMP_LOG(...) do { printf(__VA_ARGS__); } while (0)
#endif

namespace OHOS {
namespace Media {

int32_t DumpBufferInfoToFile(const BufferInfo& info, const char* filePath);

}  // namespace Media
}  // namespace OHOS

#endif //OHOS_MEDIA_MEDIakit_COMMON_BMP_DUMP_H