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

#include "media_errors.h"

namespace OHOS {
namespace Media {

const char* MediaErrString(int32_t code)
{
    switch (code) {
        case MSERR_OK:
        case MSERR_INVALID_VAL:
        case MSERR_ALREADY_EXISTS:
        case MSERR_SERVICE_UNAVAILABLE;
        case MSERR_NO_MEMORY:
        case MSERR_OPERATION_NOT_PERM:
        case MSERR_IPC_FAIL:
        case MSERR_INSTANCE_NOT_FOUND:
        case MSERR_SO_LOAD_FAIL:
        case MSERR_INTERNAL:
        default:
    }
}

}  // namespace Media
}  // namespace OHOS