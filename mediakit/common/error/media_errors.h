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

#ifndef OHOS_MEDIA_MEDIAKIT_COMMON_ERROR_MEDIA_ERRORS_H
#define OHOS_MEDIA_MEDIAKIT_COMMON_ERROR_MEDIA_ERRORS_H

#include <cstdint>

namespace OHOS {
namespace Media {

// MediaKit service error codes (positive integers, module-specific).
// Numbered for log correlation.
enum MediaServiceErrCode : int32_t {
    MSERR_OK                  = 0,
    MSERR_INVALID_VAL         = -1,
    MSERR_ALREADY_EXISTS      = -2,
    MSERR_SERVICE_UNAVAILABLE = -3,
    MSERR_NO_MEMORY           = -4,
    MSERR_OPERATION_NOT_PERM  = -5,
    MSERR_IPC_FAIL            = -6,
    MSERR_INSTANCE_NOT_FOUND  = -7,
    MSERR_SO_LOAD_FAIL        = -8,
    MSERR_INVALID_STATE       = -9,
    MSERR_INTERNAL            = -100,
    MSERR_INVALID_PARAM       = 401,
    MSERR_FILE_OPEN_FAILED    = 5400101,
    MSERR_FORMAT_NOT_SUPPORTED = 5400102,
    MSERR_DECODE_FAILED       = 5400103,
    MSERR_NO_MEMORY_EXT       = 5400104,
    MSERR_INSTANCE_BUSY       = 5400105,
    MSERR_SEEK_FAILED         = 5400106,
};

// Textual hint used only by DFX tooling, never printed to user logs.
const char* MediaErrString(int32_t code);

} // namespace Media
} // namespace OHOS

#endif // OHOS_MEDIA_MEDIAKIT_COMMON_ERROR_MEDIA_ERRORS_H
