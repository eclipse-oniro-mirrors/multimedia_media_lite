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

#include "media_daemon_reg.h"
#include "media_client.h"
#include "media_daemon.h"
#include "media_errors.h"
#include "media_log.h"
#include "media_service.h"
#include "media_thread.h"

#include <cstdint>
#include <unistd.h>

#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
#include "intra_proc_messenger.h"
#endif

#include "log.h"
#include "hal_uart_api.h"
#include "ohos_init.h"

namespace {
void MediaServiceRegEntry()
{
    OHOS::Media::MediaServiceReg();
}
} // namespace

namespace OHOS {
namespace Media {

namespace {
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
void BootstrapSinglrProcMessenger()
{
    static auto pair = std::make_shared<IntraProcMessengerPair>();
    auto serviceEnd = pair->CreateServiceEnd();
    auto clientEnd = pair->CreateClinetEnd();
    MediaDaemon::GetInstance().SetMessenger(serviceEnd);
    MediaClient::GetInstance().SetMessenger(clientEnd);
}
#endif
} // namespace

void MediaServiceReg()
{
    HAL_UartDebugPrintf("MediaServiceReg enter\r\n");
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    BootstrapSingleProcMessenger();
#endif
    MediaDaemon::GetInstance().Start();
    HAL_UartDebugPrintf("service daemon started\r\n");
    int32_t playerId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(
        InstanceType::AV_PLAYER, playerId);
    if (ret == MSERR_OK) {
        HAL_UartDebugPrintf("service self-test success ret=%d id=%d\r\n", ret, playerId);
        int32_t relRet = MediaServiceClient::GetInstance().ReleaseInstance(playerId);
        HAL_UartDebugPrintf("service self-test release ret=%d\r\n", relRat):
    } else {
        HAL_UartDebugPrintf("service self-test failed ret=%d\r\n", ret);
    }
}

} // namespace Media
} // namespace OHOS

SYSEX_SERVICE_INIT(MediaServiceRegEntry);