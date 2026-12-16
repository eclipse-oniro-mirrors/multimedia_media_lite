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
        case MSERR_OK:                  return "ok";
        case MSERR_INVALID_VAL:         return "invalid value";
        case MSERR_ALREADY_EXISTS:      return "instance already exists";
        case MSERR_SERVICE_UNAVAILABLE: return "service unavailable";
        case MSERR_NO_MEMORY:           return "no memory";
        case MSERR_OPERATION_NOT_PERM:  return "operation not permitted";
        case MSERR_IPC_FAIL:            return "ipc failure";
        case MSERR_INSTANCE_NOT_FOUND:  return "instance not found";
        case MSERR_SO_LOAD_FAIL:        return "so load failure";
        case MSERR_INTERNAL:            return "internal error";
        default:                        return "unknown";
    }
}

}  // namespace Media
}  // namespace OHOS