
























#include "media_slim_avrecorder.h"

#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "media_errors.h"
#include "media_log.h"
#include "media_clock.h"
#include "media_service.h"
#include "recorder_error_mapping.h"
#include "hal_uart_api.h"

#include <ctime>

namespace {

using OHOS::Media::ToRecorderSlimErrorCode;
using OHOS::Media::TraceNowMs;
using OHOS::Media::AudioCaptureSourceType;
using OHOS::Media::AVFileOutputProfile;
using OHOS::Media::AVMetadataItem;
using OHOS::Media::AVRecorderLiteState;
using OHOS::Media::AVRecordingInfo;
using OHOS::Media::CALLER_CAPI;
using OHOS::Media::EventListener;
using OHOS::Media::InstanceEvent;
using OHOS::Media::InstanceType;
using OHOS::Media::MediaServiceClient;
using OHOS::Media::OutputFormatType;
using OHOS::Media::RecorderCallback;
using OHOS::Media::VideoCaptureProfile;
using OHOS::Media::VideoCaptureSourceType;






MediaSlim_AVRecorder_State ToSlimState(AVRecorderLiteState state)
{
    switch (state) {
        case AVRecorderLiteState::IDLE:
            return MEDIA_SLIM_AVRECORDER_STATE_IDLE;
        case AVRecorderLiteState::PREPARED:
            return MEDIA_SLIM_AVRECORDER_STATE_PREPARED;
        case AVRecorderLiteState::RECORDING:
            return MEDIA_SLIM_AVRECORDER_STATE_RECORDING;
        case AVRecorderLiteState::COMPLETED:
            return MEDIA_SLIM_AVRECORDER_STATE_COMPLETED;
        case AVRecorderLiteState::ERROR:
        default:
            return MEDIA_SLIM_AVRECORDER_STATE_ERROR;
    }
}



MediaSlimErrorCode ToOutputFormat(MediaSlimContainerFormat filetype, OutputFormatType &out)
{
    switch (filetype) {
        case MEDIA_SLIM_CONTAINER_AUDIO_AMR:
            out = OHOS::Media::FORMAT_AMR;
            return MEDIA_SLIM_AVERR_OK;
        case MEDIA_SLIM_CONTAINER_AUDIO_MP3:
            out = OHOS::Media::FORMAT_MP3;
            return MEDIA_SLIM_AVERR_OK;
        case MEDIA_SLIM_CONTAINER_VIDEO_MP4:
            out = OHOS::Media::FORMAT_MPEG_4;
            return MEDIA_SLIM_AVERR_OK;
        default:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
}






struct GlobalRecorderListenerState {
    std::mutex mtx;
    std::vector<std::pair<MediaSlim_AVRecorder_StateCallback, void *>> stateCbs;
    std::vector<std::pair<MediaSlim_ErrorCallback, void *>> errCbs;
};

GlobalRecorderListenerState &GlobalListenerState()
{
    static GlobalRecorderListenerState g;
    return g;
}

int32_t EnsureGlobalListenerRegistered()
{
    EventListener listener = [](const InstanceEvent &ev) {
        GlobalRecorderListenerState &g = GlobalListenerState();
        if (ev.type == "error") {
            std::vector<std::pair<MediaSlim_ErrorCallback, void *>> cbs;
            {
                std::lock_guard<std::mutex> lock(g.mtx);
                cbs = g.errCbs;
            }
            HAL_UartDebugPrintf(
                "[REC-JOINT] GlobalListener::OnError inst=%d code=%d errCbs=%d",
                ev.instanceId, ev.code, static_cast<int>(cbs.size()));
            MediaSlimErrorCode slimCode = ToRecorderSlimErrorCode(ev.code);
            for (const auto &item : cbs) {
                item.first(slimCode, ev.extra.c_str(), item.second);
            }
            return;
        }
        std::vector<std::pair<MediaSlim_AVRecorder_StateCallback, void *>> cbs;
        {
            std::lock_guard<std::mutex> lock(g.mtx);
            cbs = g.stateCbs;
        }
        MediaSlim_AVRecorder_State slimState =
            ToSlimState(static_cast<AVRecorderLiteState>(ev.code));
        HAL_UartDebugPrintf(
            "[REC-JOINT] GlobalListener::OnStateChange inst=%d state=%d cbs=%d",
            ev.instanceId, static_cast<int32_t>(slimState), static_cast<int>(cbs.size()));
        for (const auto &item : cbs) {
            HAL_UartDebugPrintf("[REC-T] evt-app inst=%d state=%d ts=%llu",
                ev.instanceId, static_cast<int32_t>(slimState),
                static_cast<unsigned long long>(TraceNowMs()));
            item.first(slimState, item.second);
        }
    };
    int32_t ret = MediaServiceClient::GetInstance().RegisterEventListener(0, listener);
    HAL_UartDebugPrintf(
        "[REC-JOINT] MediaSlim_AVRecorder::EnsureGlobalListenerRegistered ret=%d", ret);
    return ret;
}



int32_t ToInternalMs(int32_t jsValue)
{
    return (jsValue < 0) ? 0 : jsValue;
}




class CApiCallerScope {
public:
    CApiCallerScope() : prev_(MediaServiceClient::GetInstance().GetCallerTag())
    {
        MediaServiceClient::GetInstance().SetCallerTag(CALLER_CAPI);
    }
    ~CApiCallerScope()
    {
        MediaServiceClient::GetInstance().SetCallerTag(prev_);
    }
    CApiCallerScope(const CApiCallerScope &) = delete;
    CApiCallerScope &operator=(const CApiCallerScope &) = delete;

private:
    int32_t prev_;
};







std::mutex &MetaKeyMutex()
{
    static std::mutex m;
    return m;
}

std::map<std::string, int32_t> &MetaKeyRegistry()
{
    static std::map<std::string, int32_t> reg = {
        {MEDIA_SLIM_KEY_MIME_TYPE,        1},
        {MEDIA_SLIM_KEY_MEDIA_DURATION,   2},
        {MEDIA_SLIM_KEY_CREATION_DATE,    3},
        {MEDIA_SLIM_KEY_CREATION_LOCATION, 4},
        {MEDIA_SLIM_KEY_VIDEO_RESOLUTION, 5},
        {MEDIA_SLIM_KEY_VIDEO_ROTATION,   6},
    };
    return reg;
}

int32_t LookupMetaKey(const std::string &key)
{
    std::lock_guard<std::mutex> lock(MetaKeyMutex());
    auto &reg = MetaKeyRegistry();
    auto it = reg.find(key);
    if (it != reg.end()) {
        return it->second;
    }
    int32_t next = static_cast<int32_t>(reg.size()) + 1;
    reg.emplace(key, next);
    return next;
}





std::mutex &RegistryMutex()
{
    static std::mutex m;
    return m;
}

std::vector<MediaSlim_AVRecorder *> &RecorderRegistry()
{
    static std::vector<MediaSlim_AVRecorder *> reg;
    return reg;
}

} // namespace





extern "C" {











struct RecorderControl {
    std::mutex mtx;
    std::vector<std::pair<MediaSlim_AVRecorder_StateCallback, void *>> stateCbs;
    std::vector<std::pair<MediaSlim_ErrorCallback, void *>> errCbs;
    std::string lastError;
    int32_t lastErrorType = 0;

    void DispatchState(AVRecorderLiteState state)
    {
        std::vector<std::pair<MediaSlim_AVRecorder_StateCallback, void *>> listeners;
        {
            std::lock_guard<std::mutex> lock(mtx);
            listeners = stateCbs;
        }
        MediaSlim_AVRecorder_State slimState = ToSlimState(state);

        REC_LOGI("DispatchState app onStateChange state=%d listeners=%d",
            static_cast<int32_t>(slimState), static_cast<int>(listeners.size()));
        for (const auto &item : listeners) {
            item.first(slimState, item.second);
        }
    }

    void DispatchError(int32_t errorType, int32_t code, const std::string &message)
    {
        std::vector<std::pair<MediaSlim_ErrorCallback, void *>> listeners;
        {
            std::lock_guard<std::mutex> lock(mtx);
            listeners = errCbs;
            lastError = message;
            lastErrorType = errorType;
        }
        MediaSlimErrorCode slimCode = ToRecorderSlimErrorCode(code);


        REC_LOGE("DispatchError app onError type=%d code=%d slimCode=%d listeners=%d msg=%s",
            errorType, code, static_cast<int32_t>(slimCode),
            static_cast<int>(listeners.size()), message.c_str());
        for (const auto &item : listeners) {
            item.first(slimCode, message.c_str(), item.second);
        }
    }
};

struct MediaSlim_AVRecorder {
    int32_t instanceId = 0;


    std::string name;
    std::string path;
    int32_t ownerUID = 0;
    std::shared_ptr<RecorderControl> ctl = std::make_shared<RecorderControl>();
    std::shared_ptr<RecorderCallback> callback;




    int32_t EnsureCallbackRegistered()
    {
        if (callback == nullptr) {
            return OHOS::Media::MSERR_NO_MEMORY;
        }
        return MediaServiceClient::GetInstance().SetRecorderCallback(instanceId, callback);
    }
};

MediaSlim_AVRecorder *MediaSlim_AVRecorder_Create(void)
{
    CApiCallerScope callerScope;
    int32_t instanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(
        InstanceType::AV_RECORDER, instanceId);
    if (ret != OHOS::Media::MSERR_OK) {
        REC_LOGE("c api create recorder fail ret=%d", ret);
        return nullptr;
    }
    MediaSlim_AVRecorder *recorder = new (std::nothrow) MediaSlim_AVRecorder();
    if (recorder == nullptr) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
        return nullptr;
    }
    recorder->instanceId = instanceId;
    recorder->callback = std::make_shared<RecorderCallback>();
    std::weak_ptr<RecorderControl> weakCtl = recorder->ctl;
    recorder->callback->onStateChange = [weakCtl](const AVRecordingInfo &info) {
        if (auto ctl = weakCtl.lock()) {
            ctl->DispatchState(info.state);
        }
    };
    recorder->callback->onError = [weakCtl](int32_t errorType, int32_t code,
                                            const std::string &message) {
        if (auto ctl = weakCtl.lock()) {
            ctl->DispatchError(errorType, code, message);
        }
    };
    {
        std::lock_guard<std::mutex> lock(RegistryMutex());
        RecorderRegistry().push_back(recorder);
    }
    return recorder;
}

MediaSlim_AVRecorder **MediaSlim_AVRecorder_GetAll(uint32_t *size)
{
    CApiCallerScope callerScope;
    if (size == nullptr) {
        return nullptr;
    }
    *size = 0;


    std::vector<AVRecordingInfo> infos;
    int32_t ret = MediaServiceClient::GetInstance().QueryAllRecorderLite(infos);
    if (ret != OHOS::Media::MSERR_OK) {
        REC_LOGE("c api getall fail ret=%d", ret);
        return nullptr;
    }
    static std::vector<MediaSlim_AVRecorder *> s_result; // valid until next call
    s_result.clear();
    std::lock_guard<std::mutex> lock(RegistryMutex());
    for (MediaSlim_AVRecorder *recorder : RecorderRegistry()) {
        for (const auto &info : infos) {
            if (info.instanceId == recorder->instanceId) {
                s_result.push_back(recorder);
                break;
            }
        }
    }
    *size = static_cast<uint32_t>(s_result.size());
    return s_result.empty() ? nullptr : s_result.data();
}

MediaSlimErrorCode MediaSlim_AVRecorder_SetAudioProfile(MediaSlim_AVRecorder *recorder,
                                                        MediaSlimAudioCaptureSourceType type,
                                                        const MediaSlimAudioCodecProfile *profile)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    AudioCaptureSourceType source;
    switch (type) {
        case MEDIA_SLIM_AUDIO_CAPTURE_SOURCE_NONE:
            source = OHOS::Media::AUDIO_CAPTRUE_SOURCE_NONE;
            break;
        case MEDIA_SLIM_AUDIO_CAPTURE_SOURCE_MIC:
            source = OHOS::Media::AUDIO_CAPTRUE_SOURCE_MIC;
            break;
        default:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }



    if (profile != nullptr && (profile->codecBitRate < 0 || profile->sampleRate < 0 ||
                               profile->channels < 0)) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    int32_t ret = MediaServiceClient::GetInstance().SetAudioProfile(recorder->instanceId, source);


    REC_LOGI("[CAPI] set audio profile src=%d br=%d rate=%d",
               static_cast<int32_t>(type),
               profile == nullptr ? -1 : profile->codecBitRate,
               profile == nullptr ? -1 : profile->sampleRate);
    REC_LOGI("[CAPI] set audio profile ch=%d ret=%d",
               profile == nullptr ? -1 : profile->channels, ret);
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_SetVideoProfile(MediaSlim_AVRecorder *recorder,
                                                       MediaSlimVideoCaptureSourceType type,
                                                       const MediaSlimVideoCodecProfile *profile)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr || profile == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    VideoCaptureSourceType source;
    switch (type) {
        case MEDIA_SLIM_VIDEO_CAPTURE_SOURCE_NONE:
            source = OHOS::Media::VIDEO_CAPTRUE_SOURCE_NONE;
            break;
        case MEDIA_SLIM_VIDEO_CAPTURE_SOURCE_YUV:
            source = OHOS::Media::VIDEO_CAPTRUE_SOURCE_YUV;
            break;
        case MEDIA_SLIM_VIDEO_CAPTURE_SOURCE_ES:
            source = OHOS::Media::VIDEO_CAPTRUE_SOURCE_ES;
            break;
        default:
            return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    VideoCaptureProfile cppProfile;
    cppProfile.bitrate = profile->codecBitRate;
    cppProfile.framerate = profile->frameRate;
    cppProfile.width = profile->resolution.width;
    cppProfile.height = profile->resolution.height;
    int32_t ret = MediaServiceClient::GetInstance().SetVideoProfile(
        recorder->instanceId, source, cppProfile);


    REC_LOGI("[CAPI] set video profile src=%d %ux%u", static_cast<int32_t>(type),
               cppProfile.width, cppProfile.height);
    REC_LOGI("[CAPI] set video profile @%u br=%u ret=%d",
               cppProfile.framerate, cppProfile.bitrate, ret);
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_SetMediaInfo(MediaSlim_AVRecorder *recorder,
                                                    const MediaSlim_Format *data)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }


    std::vector<AVMetadataItem> items;
    if (data != nullptr) {
        uint32_t count = MediaSlim_FormatGetItemCount(data);
        items.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const char *key = nullptr;
            if (MediaSlim_FormatGetKeys(data, i, &key) != MEDIA_SLIM_AVERR_OK || key == nullptr) {
                continue;
            }
            AVMetadataItem item;
            item.key = LookupMetaKey(key);


            item.keyName = key;



            const char *str = nullptr;
            int32_t i32 = 0;
            int64_t i64 = 0;
            if (MediaSlim_FormatGetString(data, key, &str)) {
                item.strValue = str;
                item.isString = true;
            } else if (MediaSlim_FormatGetInt32(data, key, &i32)) {
                item.intValue = i32;
                item.isString = false;
            } else if (MediaSlim_FormatGetInt64(data, key, &i64)) {
                item.intValue = static_cast<int32_t>(i64);
                item.isString = false;
            } else {
                continue;
            }
            items.push_back(item);
        }
    }
    int32_t ret = MediaServiceClient::GetInstance().SetMediaInfo(recorder->instanceId, items);
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_SetFileOutputProfile(MediaSlim_AVRecorder *recorder,
                                                            const MediaSlimFileOutputProfile *profile)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr || profile == nullptr || profile->path == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    AVFileOutputProfile cppProfile;
    cppProfile.outputPath = profile->path;
    MediaSlimErrorCode fmtRet = ToOutputFormat(profile->filetype, cppProfile.outputFormat);
    if (fmtRet != MEDIA_SLIM_AVERR_OK) {
        return fmtRet;
    }

    cppProfile.maxDurationMs = ToInternalMs(profile->maxDurationMs);
    cppProfile.segmentIntervalMs = ToInternalMs(profile->fragmentIntervalMs);
    int32_t ret = MediaServiceClient::GetInstance().SetFileOutputProfile(recorder->instanceId, cppProfile);

    REC_LOGI("[CAPI] set file output fmt=%d path=%s maxDur=%d frag=%d ret=%d",
               static_cast<int32_t>(cppProfile.outputFormat), cppProfile.outputPath.c_str(),
               cppProfile.maxDurationMs, cppProfile.segmentIntervalMs, ret);
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_Prepare(MediaSlim_AVRecorder *recorder)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    return ToRecorderSlimErrorCode(MediaServiceClient::GetInstance().PrepareRecorder(recorder->instanceId));
}

MediaSlimErrorCode MediaSlim_AVRecorder_Start(MediaSlim_AVRecorder *recorder)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    return ToRecorderSlimErrorCode(MediaServiceClient::GetInstance().StartRecorder(recorder->instanceId));
}

MediaSlimErrorCode MediaSlim_AVRecorder_Stop(MediaSlim_AVRecorder *recorder)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    return ToRecorderSlimErrorCode(MediaServiceClient::GetInstance().StopRecorder(recorder->instanceId));
}

MediaSlimErrorCode MediaSlim_AVRecorder_Reset(MediaSlim_AVRecorder *recorder)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    return ToRecorderSlimErrorCode(MediaServiceClient::GetInstance().ResetRecorder(recorder->instanceId));
}

MediaSlimErrorCode MediaSlim_AVRecorder_Release(MediaSlim_AVRecorder *recorder)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    {
        std::lock_guard<std::mutex> lock(RegistryMutex());
        auto &reg = RecorderRegistry();
        for (auto it = reg.begin(); it != reg.end(); ++it) {
            if (*it == recorder) {
                reg.erase(it);
                break;
            }
        }
    }
    int32_t ret = MediaServiceClient::GetInstance().ReleaseInstance(recorder->instanceId);
    delete recorder;


    if (ret == OHOS::Media::MSERR_INSTANCE_NOT_FOUND) {
        return MEDIA_SLIM_AVERR_OK;
    }
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_GetRecordingInfo(MediaSlim_AVRecorder *recorder,
                                                        MediaSlimRecordingInfo *info)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr || info == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    AVRecordingInfo cppInfo;
    int32_t ret = MediaServiceClient::GetInstance().QueryRecordingInfo(recorder->instanceId, cppInfo);
    if (ret != OHOS::Media::MSERR_OK) {
        return ToRecorderSlimErrorCode(ret);
    }


    recorder->name = cppInfo.name;
    recorder->path = cppInfo.path;


    recorder->ownerUID = 0;
    {
        OHOS::Media::InstanceInfo instInfo;
        int32_t qRet = MediaServiceClient::GetInstance().QueryInstance(recorder->instanceId, instInfo);
        if (qRet == OHOS::Media::MSERR_OK) {
            recorder->ownerUID = static_cast<int32_t>(std::strtol(instInfo.ownerUid.c_str(), nullptr, 10));
        }
    }
    info->ownerUID = recorder->ownerUID;
    info->name = recorder->name.c_str();
    info->path = recorder->path.c_str();
    info->state = ToSlimState(cppInfo.state);
    info->recordingTime = static_cast<int32_t>(cppInfo.recordingTime);
    info->maxDurationMs = static_cast<int32_t>(cppInfo.maxDurationMs);
    info->fragmentIntervalMs = static_cast<int32_t>(cppInfo.fragmentIntervalMs);
    return MEDIA_SLIM_AVERR_OK;
}





static MediaSlimErrorCode GetSurfaceIdCommon(MediaSlim_AVRecorder *recorder, uint64_t *surfaceId)
{
    REC_LOGI("[GSURF] CAPI get input surface begin inst=%d", recorder->instanceId);
    std::string surfaceInfo = MediaServiceClient::GetInstance().GetRecorderSurface(recorder->instanceId);
    if (surfaceInfo.empty()) {



        REC_LOGE("[GSURF] CAPI get input surface empty inst=%d", recorder->instanceId);
        return ToRecorderSlimErrorCode(OHOS::Media::MSERR_RECORDER_GET_SURFACE_FAIL);
    }


    uint64_t id = std::strtoull(surfaceInfo.c_str(), nullptr, 10);
    if (id == 0) {
        REC_LOGE("[GSURF] CAPI parse surface id zero inst=%d info=%s",
            recorder->instanceId, surfaceInfo.c_str());
        return ToRecorderSlimErrorCode(OHOS::Media::MSERR_RECORDER_GET_SURFACE_FAIL);
    }
    *surfaceId = id;
    REC_LOGI("[GSURF] CAPI get input surface ok inst=%d surfaceId=%llu",
        recorder->instanceId, static_cast<unsigned long long>(id));
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVRecorder_GetInputSurface(MediaSlim_AVRecorder *recorder, uint64_t *surfaceId)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr || surfaceId == nullptr) {
        REC_LOGE("[GSURF] CAPI get input surface invalid param rec=%p out=%p",
            static_cast<void*>(recorder), static_cast<void*>(surfaceId));
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    return GetSurfaceIdCommon(recorder, surfaceId);
}

MediaSlimErrorCode MediaSlim_AVRecorder_OnStateChange(MediaSlim_AVRecorder *recorder,
                                                     MediaSlim_AVRecorder_StateCallback callback,
                                                     void *userData)
{
    CApiCallerScope callerScope;
    if (callback == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    if (recorder == nullptr) {
        size_t cnt = 0;
        {
            GlobalRecorderListenerState &g = GlobalListenerState();
            std::lock_guard<std::mutex> lock(g.mtx);
            g.stateCbs.emplace_back(callback, userData);
            cnt = g.stateCbs.size();
        }
        int32_t ret = EnsureGlobalListenerRegistered();
        HAL_UartDebugPrintf(
            "[REC-JOINT] MediaSlim_AVRecorder::OnStateChange global subscribe "
            "stateCbs=%d ret=%d",
            static_cast<int>(cnt), ret);
        return ToRecorderSlimErrorCode(ret);
    }
    {
        std::lock_guard<std::mutex> lock(recorder->ctl->mtx);
        recorder->ctl->stateCbs.emplace_back(callback, userData);
    }
    int32_t ret = recorder->EnsureCallbackRegistered();
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_OffStateChange(MediaSlim_AVRecorder *recorder,
                                                      MediaSlim_AVRecorder_StateCallback callback)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        bool empty = false;
        size_t stateCnt = 0;
        size_t errCnt = 0;
        {
            GlobalRecorderListenerState &g = GlobalListenerState();
            std::lock_guard<std::mutex> lock(g.mtx);
            auto &gcbs = g.stateCbs;
            if (callback == nullptr) {
                gcbs.clear();
            } else {
                for (auto it = gcbs.begin(); it != gcbs.end();) {
                    it = (it->first == callback) ? gcbs.erase(it) : it + 1;
                }
            }
            empty = gcbs.empty() && g.errCbs.empty();
            stateCnt = gcbs.size();
            errCnt = g.errCbs.size();
        }
        int32_t ret = MEDIA_SLIM_AVERR_OK;
        if (empty) {
            ret = MediaServiceClient::GetInstance().UnregisterEventListener(0);
        }
        HAL_UartDebugPrintf(
            "[REC-JOINT] MediaSlim_AVRecorder::OffStateChange global unsubscribe "
            "stateCbs=%d errCbs=%d ret=%d",
            static_cast<int>(stateCnt), static_cast<int>(errCnt), ret);
        return MEDIA_SLIM_AVERR_OK;
    }
    std::lock_guard<std::mutex> lock(recorder->ctl->mtx);
    if (callback == nullptr) {
        recorder->ctl->stateCbs.clear();
        return MEDIA_SLIM_AVERR_OK;
    }
    auto &cbs = recorder->ctl->stateCbs;
    for (auto it = cbs.begin(); it != cbs.end();) {
        it = (it->first == callback) ? cbs.erase(it) : it + 1;
    }
    return MEDIA_SLIM_AVERR_OK;
}

MediaSlimErrorCode MediaSlim_AVRecorder_OnError(MediaSlim_AVRecorder *recorder,
                                               MediaSlim_ErrorCallback callback, void *userData)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr || callback == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    {
        std::lock_guard<std::mutex> lock(recorder->ctl->mtx);
        recorder->ctl->errCbs.emplace_back(callback, userData);
    }
    int32_t ret = recorder->EnsureCallbackRegistered();
    return ToRecorderSlimErrorCode(ret);
}

MediaSlimErrorCode MediaSlim_AVRecorder_OffError(MediaSlim_AVRecorder *recorder,
                                                MediaSlim_ErrorCallback callback)
{
    CApiCallerScope callerScope;
    if (recorder == nullptr) {
        return MEDIA_SLIM_AVERR_INVALID_PARAM;
    }
    std::lock_guard<std::mutex> lock(recorder->ctl->mtx);
    if (callback == nullptr) {
        recorder->ctl->errCbs.clear();
        return MEDIA_SLIM_AVERR_OK;
    }
    auto &cbs = recorder->ctl->errCbs;
    for (auto it = cbs.begin(); it != cbs.end();) {
        it = (it->first == callback) ? cbs.erase(it) : it + 1;
    }
    return MEDIA_SLIM_AVERR_OK;
}

} // extern "C"
