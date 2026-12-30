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

// hilog_lite direct logging (module id HILOG_MODULE_MEDIA).
#include "log.h"

// UART debug output for service startup tracing on device.
#include "hal_uart_api.h"

// ohos_init.h provides SYSEX_SERVICE_INIT, which places a function into the
// system bootstrap init section via __attribute__((section(".zinitcall..."))).
// The macro pastes the function name into a C identifier, so it cannot accept
// a C++ qualified name like OHOS::Media::MediaServiceReg — we wrap it in a
// plain extern "C" function with a simple name.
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
void BootstrapSingleProcMessenger()
{
    static auto pair = std::make_shared<IntraProcMessengerPair>();
    auto serviceEnd = pair->CreateServiceEnd();
    auto clientEnd = pair->CreateClientEnd();
    MediaDaemon::GetInstance().SetMessenger(serviceEnd);
    MediaClient::GetInstance().SetMessenger(clientEnd);
}
#endif
} // namespace

void MediaServiceReg()
{
    HAL_UartDebugPrintf("MediaServiceReg enter\r\n");
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    // In single-process mode the daemon and client share one
    // IntraProcMessengerPair; inject both ends before starting the daemon
    // so the client's first request can be drained by the daemon thread.
    BootstrapSingleProcMessenger();
#endif
    MediaDaemon::GetInstance().Start();
    HAL_UartDebugPrintf("service daemon started\r\n");
}

} // namespace Media
} // namespace OHOS

// Register with samgr_lite.
// SYSEX_SERVICE_INIT pastes the name into a C identifier, so it must receive
// a simple unqualified function name — hence the MediaServiceRegEntry wrapper.
SYSEX_SERVICE_INIT(MediaServiceRegEntry);
