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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_BMP_DUMP_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_BMP_DUMP_H

#include <cstdint>
#include <cstdio>

// Log sink override point: includers may define MEDIA_BMP_DUMP_LOG before
// including this header (e.g. route to HAL_UartDebugPrintf / WEAR_TEST_LOG).
#ifndef MEDIA_BMP_DUMP_LOG
#define MEDIA_BMP_DUMP_LOG(...) do { printf(__VA_ARGS__); } while (0)
#endif

namespace OHOS {
class SurfaceBuffer;

namespace Media {

// Dumps the NV12/NV21 frame wrapped by 'surfaceBuffer' to 'filePath' as a
// 24-bit BMP. Returns 0 on success, -1 on invalid arguments or I/O failure.
int32_t DumpSurfaceBufferToFile(SurfaceBuffer& surfaceBuffer, const char* filePath);

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_COMMON_BMP_DUMP_H
