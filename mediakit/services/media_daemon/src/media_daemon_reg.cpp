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
#include "media_pipeline.h"
#include "i_media_encoder.h"
#include "media_service.h"
#include "recoder_test_reg.h"
#include "i_audio_source.h"
#if defined(MEDIA_LITE_USE_AUDIO_LITE) && (MEDIA_LITE_USE_AUDIO_LITE == 1)
#include "recorder_audio_capturer_source.h"
#endif
#if defined(MEDIA_LITER_USE_FFMPEG_MUXER) && (MEDIA_LITE_USE_FFMPEG_MUXER == 1)
#include "ffmpeg_media_muxer.h"
#endif

#include <memory>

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
    REC_LOGI("[GSURF-BOOT-1] messenger pair alloc begin");
    static auto pair = std::make_shared<IntraProcMessengerPair>();
    REC_LOGI("[GSURF-BOOT-2] pair=%p", static_cast<void*>(pair.get()));
    auto serviceEnd = pair->CreateServiceEnd();
    REC_LOGI("[GSURF-BOOT-3] serviceEnd=%p", static_cast<void*>(serviceEnd.get()));
    auto clientEnd = pair->CreateClientEnd();
    REC_LOGI("[GSURF-BOOT-4] clientEnd=%p", static_cast<void*>(clientEnd.get()));
    MediaDaemon::GetInstance().SetMessenger(serviceEnd);
    REC_LOGI("[GSURF-BOOT-5] daemon singleton + SetMessenger done");
    MediaClient::GetInstance().SetMessenger(clientEnd);
    REC_LOGI("[GSURF-BOOT-6] client singleton + SetMessenger done");
    MediaDaemon::GetInstance().SetClientEventDispatcher(
        [](const MessageParcel& msg) { MediaClient::GetInstance().OnReceive(msg); });
}
#endif
} // namespace

namespace {
#if defined(MEDIA_LITE_RECORDER_SELFTEST) && (MEDIA_LITE_RECORDER_SELFTEST == 1)
constexpr int32_t SW_SELFTEST = 1;
#else
constexpr int32_t SW_SELFTEST = 0;
#endif
#if defined(MEDIA_LITE_USE_FFMPEG_MUXER) && (MEDIA_LITE_USE_FFMPEG_MUXER == 1)
constexpr int32_t SW_FFMUX = 1;
#else
constexpr int32_t SW_FFMUX = 0;
#endif
#if defined(MEDIA_LITE_RECORDER_MOCK_PIPELINE) && (MEDIA_LITE_RECORDER_MOCK_PIPELINE == 1)
constexpr int32_t SW_MOCKPIPE = 1;
#else
constexpr int32_t SW_MOCKPIPE = 0;
#endif
#if defined(MEDIA_LITE_RECORDER_MOCK_AAC_DIRECT) && (MEDIA_LITE_RECORDER_MOCK_AAC_DIRECT == 1)
constexpr int32_t SW_AACDIRECT = 1;
#else
constexpr int32_t SW_AACDIRECT = 0;
#endif
#if defined(MEDIA_LITE_RECORDER_MOCK_ES_VIDEO) && (MEDIA_LITE_RECORDER_MOCK_ES_VIDEO == 1)
constexpr int32_t SW_ESVIDEO = 1;
#else
constexpr int32_t SW_ESVIDEO = 0;
#endif
#if defined(MEDIA_LITE_USE_VENC_HAL) && (MEDIA_LITE_USE_VENC_HAL == 1)
constexpr int32_t SW_VENCHAL = 1;
#else
constexpr int32_t SW_VENCHAL = 0;
#endif
#if defined(MEDIA_LITE_RECORDER_BOOT_SELFTEST) && (MEDIA_LITE_RECORDER_BOOT_SELFTEST == 1)
constexpr int32_t SW_BOOTTEST = 1;
#else
constexpr int32_t SW_BOOTTEST = 0;
#endif
#if defined(MEDIA_LITE_RECORDER_SELFTEST_YUV) && (MEDIA_LITE_RECORDER_SELFTEST_YUV == 1)
constexpr int32_t SW_YUV = 1;
#else
constexpr int32_t SW_YUV = 0;
#endif
} // namespace

namespace {
void RegisterBringUpFactories()
{
#if defined(MEDIA_LITE_USE_FFMPEG_MUXER) && (MEDIA_LITE_USE_FFMPEG_MUXER == 1)
    SetRecorderMediaMuxerFactory([] { return CreateFfmpegMediaMuxer(); });
    REC_LOGI("[REC-FFMPEG] mp4 muxer factory registered");
#endif
#if defined(MEDIA_LITE_USE_VENC_HAL) && (MEDIA_LITE_USE_VENC_HAL == 1)
    {
        SetRecorderVideoEncoderFactory([] {
            return OHOS::Media::CreateVencHalVideoEncoder();
        });
    }
    REC_LOGI("[REC-VENC] venc hal video encoder factory registered");
#endif
#if defined(MEDIA_LITE_USE_AUDIO_LITE) && (MEDIA_LITE_USE_AUDIO_LITE == 1)
    {
        static std::shared_ptr<AudioCapturerEncodedSource> realAudioSource = CreateAudioCapturerEncodedAudioSource();
        SetRecorderAudioEncodePathQuery([] {
            return AUDIO_ENCODE_PATH_ENCODED_DIRECT;
        });
        SetRecorderEncodedAudioSourceFactory([] {
            return CreateAudioCapturerEncodedSourceShell(realAudioSource);
        });
        REC_LOGI("[REC-REAL] branch1 real audio source registered");
    }
#endif
#if defined(MEDIA_LITE_AVRECORDER_TEST) && (MEDIA_LITE_AVRECORDER_TEST == 1)
    RegisterRecorderTestFactories();
#endif
}
} // namespace

void MediaServiceReg()
{
    REC_LOGI("[REC-REG] MediaServiceReg enter");
    REC_LOGI("[REC-SW] selftest=%d ffmux=%d mockpipe=%d aacdirect=%d esvideo=%d",
        SW_SELFTEST, SW_FFMUX, SW_MOCKPIPE, SW_AACDIRECT, SW_ESVIDEO);
    REC_LOGI("[REC-SW] venchal=%d boottest=%d yuv=%d", SW_VENCHAL, SW_BOOTTEST, SW_YUV);
#if defined(MEDIA_LITE_SINGLE_PROCESS) && (MEDIA_LITE_SINGLE_PROCESS == 1)
    // In single-process mode the daemon and client share one
    // IntraProcMessengerPair; inject both ends before starting the daemon
    // so the client's first request can be drained by the daemon thread.
    BootstrapSingleProcMessenger();
#endif
    MediaDaemon::GetInstance().Start();
    REC_LOGI("[REC-REG] service daemon started");
    RegisterBringUpFactories();
#if defined(MEDIA_LITE_AVRECORDER_TEST) && (MEDIA_LITE_AVRECORDER_TEST == 1)
    StartRecorderBootSelftest();
#endif
}

} // namespace Media
} // namespace OHOS

// Register with samgr_lite.
// SYSEX_SERVICE_INIT pastes the name into a C identifier, so it must receive
// a simple unqualified function name — hence the MediaServiceRegEntry wrapper.
SYSEX_SERVICE_INIT(MediaServiceRegEntry);
