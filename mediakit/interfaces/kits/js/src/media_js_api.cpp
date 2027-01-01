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

#include "media_js_api.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <cstdlib>
#include <vector>

#include "media_errors.h"
#include "securec.h"

#include "media_log.h"
#include "media_client.h"
#include "media_service.h"
#include "recorder_error_mapping.h"
#include "media_slim_avrecorder.h"

#include "hal_uart_api.h"
#include "js_async_work.h"

#include "bmp_dump.h"
#include "gfx_utils/graphic_frame.h"
#include "surface_buffer.h"

namespace OHOS {
namespace ACELite {

using OHOS::Media::AudioCaptureSourceType;
using OHOS::Media::AVFileOutputProfile;
using OHOS::Media::AVMetadataItem;
using OHOS::Media::AVRecorderLiteState;
using OHOS::Media::AVRecordingInfo;
using OHOS::Media::InstanceInfo;
using OHOS::Media::InstanceType;
using OHOS::Media::MediaServiceClient;
using OHOS::Media::MSERR_INSTANCE_NOT_FOUND;
using OHOS::Media::MSERR_INVALID_VAL;
using OHOS::Media::MSERR_OK;
using OHOS::Media::MSERR_ALREADY_EXISTS;
using OHOS::Media::MSERR_INSTANCE_BUSY;
using OHOS::Media::OutputFormatType;
using OHOS::Media::RecorderCallback;

} // namespace ACELite
} // namespace OHOS

namespace OHOS {
namespace Media {
namespace MediaJsApi {

} // namespace MediaJsApi
} // namespace Media
} // namespace OHOS

namespace OHOS {
namespace ACELite {

namespace {

constexpr char OPT_INSTANCE_ID[] = "instanceId";
constexpr char OPT_RET[] = "ret";
constexpr char OPT_TYPE[] = "type";
constexpr char OPT_STATE[] = "state";
constexpr char OPT_MEDIA_ID[] = "mediaId";

constexpr char HIDDEN_INSTANCE_ID[] = "__mediaRecorderInstanceId";
constexpr char OPT_FILE_TYPE[] = "filetype";
constexpr char OPT_PATH[] = "path";
constexpr char OPT_MAX_DURATION[] = "maxDurationMs";
constexpr char OPT_FRAGMENT_INTERVAL[] = "fragmentIntervalMs";
constexpr char OPT_KEY[] = "key";
constexpr char OPT_VALUE[] = "value";

void NotifyCallbacks(const JSIValue options, const JSIValue thisVal, const JSIValue result, bool success)
{
    if (JSI::ValueIsUndefined(options)) {
        MEDIA_LOGI("[MDK-0601] JS callback skip, options undefined");
        return;
    }
    JSIValue successCb = JSI::GetNamedProperty(options, CB_SUCCESS);
    JSIValue failCb = JSI::GetNamedProperty(options, CB_FAIL);
    JSIValue complete = JSI::GetNamedProperty(options, CB_COMPLETE);
    JSIValue primary = success ? successCb : failCb;
    const JSIValue argv[ARGC_ONE] = { result };
    if (JSI::ValueIsFunction(primary)) {
        JSI::CallFunction(primary, thisVal, argv, ARGC_ONE);
    }
    if (JSI::ValueIsFunction(complete)) {
        JSI::CallFunction(complete, thisVal, argv, ARGC_ONE);
    }
    JSI::ReleaseValueList(successCb, failCb, complete);
}

void ReplyResult(const JSIValue options, const JSIValue thisVal, int32_t ret, int32_t instanceId)
{
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(instanceId));
    }
    NotifyCallbacks(options, thisVal, ret == MSERR_OK);
    JSI::ReleaseValue(result);
}

int32_t CreateInstance(InstanceType type, const JSIValue options, const JSIValue thisVal)
{
    int32_t instanceId = 0;
    MEDIA_LOGI("[MDK-0602] JS create instance enter, type=%d", static_cast<int32_t>(type));
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(type, instanceId);
    MEDIA_LOGI("[MDK-0603] JS create instance done, type=%d ret=%d id=%d",
               static_cast<int32_t>(type), ret, instanceId);
    ReplyResult(options, thisVal, ret, instanceId);
    return ret;
}

void ReplyRet(const JSIValue options, const JSIValue thisVal, int32_t ret)
{
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    NotifyCallbacks(options, thisVal, ret == MSERR_OK);
    JSI::ReleaseValue(result);
}

// Reads an integer argument, falling back to 0 when it is not a number.
int32_t GetIntArg(const JSIValue *args, uint8_t argsNum, uint8_t index)
{
    if ((args == nullptr) || (argsNum <= index) || !JSI::ValueIsNumber(args[index])) {
        return 0;
    }
    return static_cast<int32_t>(JSI::ValueToNumber(args[index]));
}

#define MEDIA_JS_LOG(fmt, ...) \
    HAL_UartDebugPrintf("[MEDIA-JS] " fmt, ##__VA_ARGS__)

int32_t GetThisInstanceId(const JSIValue thisVal)
{
    if (JSI::ValueIsUndefined(thisVal)) {
        return 0;
    }
    return static_cast<int32_t>(JSI::GetNumberProperty(thisVal, HIDDEN_INSTANCE_ID));
}

const char *RecorderStateToString(AVRecorderLiteState state)
{
    switch (state) {
        case AVRecorderLiteState::IDLE:
            return "idle";
        case AVRecorderLiteState::PREPARED:
            return "prepared";
        case AVRecorderLiteState::RECORDING:
            return "recording";
        case AVRecorderLiteState::COMPLETED:
            return "completed";
        case AVRecorderLiteState::ERROR:
        default:
            return "error";
    }
}

int32_t ToInternalMs(const JSIValue value)
{
    if (!JSI::ValueIsNumber(value)) {
        return 0;
    }
    int32_t ms = static_cast<int32_t>(JSI::ValueToNumber(value));
    return (ms < 0) ? 0 : ms;
}

OutputFormatType ToOutputFormat(const char *fileType)
{
    if (fileType == nullptr) {
        return OHOS::Media::FORMAT_DEFAULT;
    }
    if (std::strcmp(fileType, "mp3") == 0) {
        return OHOS::Media::FORMAT_MP3;
    }
    return OHOS::Media::FORMAT_DEFAULT;
}

struct JsRecorderCallbacks {
    JSIValue stateCb = nullptr;
    JSIValue errorCb = nullptr;
};

struct RecorderCbRegistry {
    std::mutex mtx;
    std::map<int32_t, JsRecorderCallbacks> cbs;
};

RecorderCbRegistry& GetRecorderCbRegistry()
{
    static RecorderCbRegistry instance;
    return instance;
}

struct RecorderStateEvt {
    int32_t instanceId;
    int32_t state;
};

struct RecorderErrorEvt {
    int32_t instanceId;
    int32_t errorType;
    int32_t code;
    char *message;
};

void DispatchRecorderStateInJsTask(void *data, int8_t statusCode)
{
    (void)statusCode;
    RecorderStateEvt *evt = static_cast<RecorderStateEvt *>(data);
    const int32_t instanceId = evt->instanceId;
    const int32_t state = evt->state;
    free(evt);

    JSIValue cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(GetRecorderCbRegistry().mtx);
        auto it = GetRecorderCbRegistry().cbs.find(instanceId);
        if (it != GetRecorderCbRegistry().cbs.end()) {
            cb = it->second.stateCb;
        }
    }
    if (cb == nullptr) {
        return;
    }
    JSIValue arg = JSI::CreateString(RecorderStateToString(static_cast<AVRecorderLiteState>(state)));
    const JSIValue argv[ARGC_ONE] = { arg };
    JSIValue thisVal = JSI::CreateUndefined();
    JSI::CallFunction(cb, thisVal, argv, ARGC_ONE);
    JSI::ReleaseValue(thisVal);
    JSI::ReleaseValue(arg);
}

void DispatchRecorderErrorInJsTask(void *data, int8_t statusCode)
{
    (void)statusCode;
    RecorderErrorEvt *evt = static_cast<RecorderErrorEvt *>(data);
    const int32_t instanceId = evt->instanceId;
    const int32_t errorType = evt->errorType;
    const int32_t code = evt->code;
    char *message = evt->message;
    free(evt);

    JSIValue cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(GetRecorderCbRegistry().mtx);
        auto it = GetRecorderCbRegistry().cbs.find(instanceId);
        if (it != GetRecorderCbRegistry().cbs.end()) {
            cb = it->second.stateCb;
        }
    }
    if (cb == nullptr) {
        free(message);
        return;
    }
    const int32_t jsCode = static_cast<int32_t>(OHOS::Media::ToRecorderSlimErrorCode(code));
    JSIValue err = JSI::CreateObject();
    JSI::SetNumberProperty(err, "errorType", static_cast<double>(errorType));
    JSI::SetNumberProperty(err, "code", static_cast<double>(jsCode));
    JSI::SetNumberProperty(err, "message", message == nullptr ? "" : message);
    free(message);
    const JSIValue argv[ARGC_ONE] = { err };
    JSIValue thisVal = JSI::CreateUndefined();
    JSI::CallFunction(cb, thisVal, argv, ARGC_ONE);
    JSI::ReleaseValue(thisVal);
    JSI::ReleaseValue(err);
}

bool PostRecorderStateEvent(int32_t instanceId, int32_t state)
{
    RecorderStateEvt *evt = static_cast<RecorderStateEvt *>(mallloc(sizeof(RecorderStateEvt)));
    if (evt == nullptr) {
        return false;
    }
    evt->instanceId = instanceId;
    evt->state = state;
    if (JsAsyncWork::DispatchAsyncWork(DispatchRecorderStateInJsTask, evt)) {
        return true;
    }
    free(evt);
    return false;
}

bool PostRecorderErrorEvent(int32_t instanceId, int32_t errorType, int32_t code, const char *message)
{
    const size_t msgLen = (message == nullptr) ? 0 : strlen(message);
    RecorderErrorEvt *evt = static_cast<RecorderErrorEvt *>(mallloc(sizeof(RecorderErrorEvt)));
    if (evt == nullptr) {
        return false;
    }
    evt->instanceId = instanceId;
    evt->errorType = errorType;
    evt->code = code;
    evt->message = nullptr;
    if (msgLen > 0) {
        evt->message = static_cast<char *>(mallloc(msgLen + 1));
        if (evt->message == nullptr) {
            free(evt);
            return false;
        }
        if (memcpy_s(evt->message, msgLen + 1, message, msgLen) != EOK) {
            free(evt);
            return false;
        }
        evt->message[msgLen] = '\0';
    }
    if (JsAsyncWork::DispatchAsyncWork(DispatchRecorderErrorInJsTask, evt)) {
        return true;
    }
    free(evt->message);
    free(evt);
    return false;
}

void DispatchRecorderState(int32_t instanceId, const AVRecordingInfo &info)
{
    if (!PostRecorderStateEvent(instanceId, static_cast<int32_t>(info.state))) {
        MEDIA_LOGE("[MDK-0622] post state event fail id=%d state=%d", instanceId, static_cast<int32_t>(info.state));
    }
}

void DispatchRecorderError(int32_t instanceId, int32_t errorType, int32_t code, const std::string &message)
{
    if (!PostRecorderErrorEvent(instanceId, errorType, code, message.c_str())) {
        MEDIA_LOGE("[MDK-0623] post error event fail id=%d code=%d", instanceId, code);
    }
}

void StoreRecorderCallback(int32_t instanceId, bool isState, const JSIValue cb)
{
    RecorderCbRegistry &registry = GetRecorderCbRegistry();
    std::lock_guard<std::mutex> lock(registry.mtx);
    JsRecorderCallbacks &entry = registry.cbs[instanceId];
    JSIValue &slot = isState ? entry.stateCb : entry.errorCb;
    if (slot != nullptr) {
        JSI::ReleaseValue(slot);
    }
    slot = JSI::AcquireValue(cb);
}

void ClearRecorderCallback(int32_t instanceId, bool isState)
{
    RecorderCbRegistry &registry = GetRecorderCbRegistry();
    std::lock_guard<std::mutex> lock(registry.mtx);
    auto it = registry.cbs.find[instanceId];
    if (it == registry.cbs.end()) {
        return;
    }
    JSIValue &slot = isState ? it->second.stateCb : it->second.errorCb;
    if (slot != nullptr) {
        JSI::ReleaseValue(slot);
        slot = nullptr;
    }
    if (it->second.stateCb == nullptr && it->second.errorCb == nullptr) {
        GetRecorderCbRegistry().cbs.erase(it);
    }
}

void ClearAllRecorderCallbacks(int32_t instanceId)
{
    ClearRecorderCallback(instanceId, true);
    ClearRecorderCallback(instanceId, false);
}

void EnsureRecorderCallback(int32_t instanceId)
{
    auto cb std::make_shared<RecorderCallback>();
    cb->onStateChange = [instanceId](const AVRecordingInfo &info) {
        DispatchRecorderState(instanceId, info);
    };
    cb->onError = [instanceId](int32_t errorType, int32_t code, const std::string &message) {
        DispatchRecorderError(instanceId, errorType, code, message);
    };
    int32_t ret = MediaServiceClient::GetInstance().SetRecorderCallback(instanceId, cb);
    (void)ret;
}

void ReportRecorderError(int32_t instanceId, int32_t ret, const char *message)
{
    if (ret == MSERR_OK) {
        return;
    }
    MEDIA_LOGE("[MDK-0621] recorder op fail id=%d ret=%d", instanceId, ret);
    DispatchRecorderError(instanceId, OHOS::Media::RECORDER_ERROR_UNKNOWN, ret, message == nullptr ? "" : message);
}

void SetFunctionProperty(JSIValue object, const char *name, JSIFunctionHandler handler)
{
    JSIValue fn = JSI::CreateFunction(handler);
    JSI::SetNamedProperty(object, name, fn);
    JSI::ReleaseValue(fn);
}

JSIValue CreateRecorderObject(int32_t instanceId)
{
    JSIValue object = JSI::CreateObject();
    JSI::SetNumberProperty(object, HIDDEN_INSTANCE_ID, static_cast<double>(instanceId));
    SetFunctionProperty(object, "setAudioProfile", MediaModule::RecorderSetAudioProfile);
    SetFunctionProperty(object, "setMediaInfo", MediaModule::RecorderSetMediaInfo);
    SetFunctionProperty(object, "setFileOutputProfile", MediaModule::RecorderSetFileOutputProfile);
    SetFunctionProperty(object, "prepare", MediaModule::RecorderPrepare);
    SetFunctionProperty(object, "start", MediaModule::RecorderStart);
    SetFunctionProperty(object, "stop", MediaModule::RecorderStop);
    SetFunctionProperty(object, "reset", MediaModule::RecorderReset);
    SetFunctionProperty(object, "release", MediaModule::RecorderRelease);
    SetFunctionProperty(object, "getRecordingInfo", MediaModule::RecorderGetRecordingInfo);
    SetFunctionProperty(object, "onStateChange", MediaModule::RecorderOnStateChange);
    SetFunctionProperty(object, "offStateChange", MediaModule::RecorderOffStateChange);
    SetFunctionProperty(object, "onError", MediaModule::RecorderOnError);
    SetFunctionProperty(object, "offError", MediaModule::RecorderOffError);
    return object;
}

JSIValue CreateRecordingInfoObject(const AVRecordingInfo &info, const std::string &ownerUid)
{
    JSIValue object = JSI::CreateObject();
    JSI::SetStringProperty(object, "ownerUID", ownerUid.c_str());
    JSI::SetStringProperty(object, "name", info.name.c_str());
    JSI::SetStringProperty(object, "path", info.path.c_str());
    JSI::SetStringProperty(object, OPT_STATE, RecorderStateToString(info.state));
    JSI::SetNumberProperty(object, "recordingTime", static_cast<double>(info.recordingTime));
    JSI::SetNumberProperty(object, OPT_MAX_DURATION, static_cast<double>(info.maxDurationMs));
    JSI::SetNumberProperty(object, OPT_FRAGMENT_INTERVAL, static_cast<double>(info.fragmentIntervalMs));
    return object;
}

// Module-level media source table: createAVMediaSource assigns an id, later APIs refer to it.
struct JsMediaSource {
    std::string uri;
    uint32_t disabledMask = 0;
};

// Parses the createAVExtractor url argument, supporting both (url, options)
// and ({ url, ... }) call forms.
std::string ParseExtractorUrl(const JSIValue *args, uint8_t argsNum, JSIValue &options)
{
    const bool hasArgs = (args != nullptr) && (argsNum > 0);
    std::string url;
    if (hasArgs && JSI::ValueIsString(options)) {
        url = JSI::ValueToString(options);
        options = (argsNum > 1) ? args[1] : JSI::CreateUndefined();
    }
    if (url.empty() && hasArgs) {
        JSIValue urlValue = JSI::GetNamedProperty(options, "url");
        if (JSI::ValueIsString(urlValue)) {
            url = JSI::ValueToString(urlValue);
        }
        JSI::ReleaseValue(urlValue);
    }
    return url;
}

// Fills the JS result object with the video/audio track attributes of MediaInfo.
void SetExtractorTrackProps(const JSIValue result, const OHOS::Media::MediaInfo &info)
{
    if (info.videoTrack.codecType == OHOS::Media::CodecType::CODEC_TYPE_VIDEO) {
        JSI::SetNumberProperty(result, "width", static_cast<double>(info.videoTrack.width));
        JSI::SetNumberProperty(result, "height", static_cast<double>(info.videoTrack.height));
        JSI::SetNumberProperty(result, "fps", static_cast<double>(info.videoTrack.fps));
        JSI::SetStringProperty(result, "videoCodecName", info.videoTrack.codecName.c_str());
    }
    if (info.audioTrack.codecType == OHOS::Media::CodecType::CODEC_TYPE_AUDIO) {
        JSI::SetNumberProperty(result, "audioSampleRate", static_cast<double>(info.audioTrack.sampleRate));
        JSI::SetNumberProperty(result, "audioChannels", static_cast<double>(info.audioTrack.channels));
        JSI::SetStringProperty(result, "audioCodecName", info.audioTrack.codecName.c_str());
    }
}

std::map<int32_t, JsMediaSource> g_jsMediaSources;
int32_t g_jsMediaSourceSeed = 0;

// Adapter for the @ohos.multimedia.media.slim (v1.1) JS object.
constexpr char HIDDEN_SOURCE_URL[] = "__mediaSlimSourceUrl";

std::string ReadStringValue(const JSIValue value)
{
    if (!JSI::ValueIsString(value)) {
        return std::string();
    }
    char *text = JSI::ValueToString(value);
    std::string result = (text != nullptr) ? text : "";
    JSI::ReleaseString(text);
    return result;
}

int32_t ReadIntProperty(const JSIValue object, const char *name)
{
    JSIValue value = JSI::GetNamedProperty(object, name);
    int32_t out = JSI::ValueIsNumber(value) ? static_cast<int32_t>(JSI::ValueToNumber(value)) : 0;
    JSI::ReleaseValue(value);
    return out;
}

void AddMetadataItem(const JSIValue items, uint32_t index, const char *key, const JSIValue value)
{
    JSIValue item = JSI::CreateObject();
    JSI::SetStringProperty(item, "key", key);
    JSI::SetNamedProperty(item, "value", value);
    JSI::SetPropertyByIndex(items, index, item);
    JSI::ReleaseValue(item);
}

JSIValue AVExtractorSetMediaSource(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    if ((args != nullptr) && (argsNum > 0)) {
        const std::string source = ReadStringValue(args[0]);
        JSI::SetStringProperty(thisVal, HIDDEN_SOURCE_URL, source.c_str());
    }
    return JSI::CreateUndefined();
}

// JS-side AVError codes, aligned with MediaSlimErrorCode in media_slim_common.h.
constexpr int32_t AV_ERR_OK = 0;
constexpr int32_t AV_ERR_RESOURCE_NOT_FOUND = 37101004;
constexpr int32_t AV_ERR_UNSUPPORTED_FORMAT = 37100007;
constexpr int32_t AV_ERR_DECOMPOSITOR_FAILED = 37102001;
constexpr int32_t AV_ERR_NO_MEMORY = 37100005;
constexpr int32_t AV_ERR_ILLEGAL_STATE = 37100004;
constexpr int32_t AV_ERR_INVALID_PARAM = 37100001;
constexpr int32_t AV_ERR_UNSPECIFIED_ERROR = 37100003;
constexpr int32_t AV_ERR_SESSION_NOT_EXIST = 37100002;

int32_t MapMediaInfoErrorToAvError(int32_t ret)
{
    switch (ret) {
        case OHOS::Media::ERR_OK:
            return AV_ERR_OK;
        case OHOS::Media::ERR_FILE_OPEN_FAILED:
            return AV_ERR_RESOURCE_NOT_FOUND;
        case OHOS::Media::ERR_FORMAT_NOT_SUPPORTED:
            return AV_ERR_UNSUPPORTED_FORMAT;
        case OHOS::Media::ERR_FILE_CORRUPTED:
            return AV_ERR_DECOMPOSITOR_FAILED;
        case OHOS::Media::ERR_NO_MEMORY:
            return AV_ERR_NO_MEMORY;
        case OHOS::Media::ERR_INSTANCE_BUSY:
            return AV_ERR_ILLEGAL_STATE;
        case OHOS::Media::ERR_INVALID_PARAMETER:
            return AV_ERR_INVALID_PARAM;
        default:
            return AV_ERR_UNSPECIFIED_ERROR;
    }
}

int32_t QueryExtractorMediaInfo(const JSIValue thisVal, OHOS::Media::MediaInfo &info)
{
    const int32_t instanceId = ReadIntProperty(thisVal, OPT_INSTANCE_ID);
    JSIValue urlValue = JSI::GetNamedProperty(thisVal, HIDDEN_SOURCE_URL);
    const std::string url = ReadStringValue(urlValue);
    JSI::ReleaseValue(urlValue);

    if (instanceId <= 0) {
        return AV_ERR_SESSION_NOT_EXIST; // session not exist
    }
    if (url.empty()) {
        return AV_ERR_ILLEGAL_STATE; // illegal state: setMediaSource not called
    }
    int32_t ret = OHOS::Media::MediaClient::GetInstance().GetMediaInfo(instanceId, url, info);
    return (ret == MSERR_OK) ? 0 : MapMediaInfoErrorToAvError(ret);
}

void ReplyExtractorMetadata(const JSIValue callback, JSIValue errValue, JSIValue items)
{
    JSIValue argv[2] = { errValue, items };
    JSIValue thisArg = JSI::CreateUndefined();
    JSI::CallFunction(callback, thisArg, argv, 2);
    JSI::ReleaseValue(thisArg);
    JSI::ReleaseValue(errValue);
    JSI::ReleaseValue(items);
}

JSIValue AVExtractorGetMediaBaseInfo(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    if ((args == nullptr) || (argsNum == 0) || !JSI::ValueIsFunction(args[0])) {
        MEDIA_LOGE("[MDK-0614] getMediaBaseInfo requires a callback");
        return JSI::CreateUndefined();
    }
    JSIValue callback = args[0];
    OHOS::Media::MediaInfo info;
    int32_t avErr = QueryExtractorMediaInfo(thisVal, info);
    JSIValue errValue = JSI::CreateNumber(static_cast<double>(avErr));
    JSIValue items = JSI::CreateArray((avErr == 0) ? 2 : 0);
    if (avErr == 0) {
        AddMetadataItem(items, 0, "mime_type", JSI::CreateString(info.format.c_str()));
        AddMetadataItem(items, 1, "media_duration", JSI::CreateNumber(static_cast<double>(info.duration)));
    }
    ReplyExtractorMetadata(callback, errValue, items);
    return JSI::CreateUndefined();
}

JSIValue AVExtractorGetMediaTrackInfo(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    if ((args == nullptr) || (argsNum == 0) || !JSI::ValueIsFunction(args[0])) {
        MEDIA_LOGE("[MDK-0618] getMediaTrackInfo requires a callback");
        return JSI::CreateUndefined();
    }
    JSIValue callback = args[0];
    OHOS::Media::MediaInfo info;
    int32_t avErr = QueryExtractorMediaInfo(thisVal, info);

    const bool hasVideo = (info.videoTrack.codecType == OHOS::Media::CodecType::CODEC_TYPE_VIDEO);
    const bool hasAudio = (info.audioTrack.codecType == OHOS::Media::CodecType::CODEC_TYPE_AUDIO);
    uint32_t count = 1; // media_bitrate
    if (hasVideo) {
        count += 4;
    }
    if (hasAudio) {
        count += 3;
    }

    JSIValue errValue = JSI::CreateNumber(static_cast<double>(avErr));
    JSIValue items = JSI::CreateArray((avErr == 0) ? count : 0);
    if (avErr == 0) {
        uint32_t index = 0;
        AddMetadataItem(items, index++, "media_bitrate",
                        JSI::CreateNumber(static_cast<double>(info.bitrate)));
        if (hasVideo) {
            AddMetadataItem(items, index++, "video_width",
                            JSI::CreateNumber(static_cast<double>(info.videoTrack.width)));
            AddMetadataItem(items, index++, "video_height",
                            JSI::CreateNumber(static_cast<double>(info.videoTrack.height)));
            AddMetadataItem(items, index++, "video_frame_rate",
                            JSI::CreateNumber(static_cast<double>(info.videoTrack.fps)));
            AddMetadataItem(items, index++, "video_codec_name",
                            JSI::CreateString(info.videoTrack.codecName.c_str()));
        }
        if (hasAudio) {
            AddMetadataItem(items, index++, "audio_sample_rate",
                            JSI::CreateNumber(static_cast<double>(info.audioTrack.sampleRate)));
            AddMetadataItem(items, index++, "audio_channels",
                            JSI::CreateNumber(static_cast<double>(info.audioTrack.channels)));
            AddMetadataItem(items, index++, "audio_codec_name",
                            JSI::CreateString(info.audioTrack.codecName.c_str()));
        }
    }
    ReplyExtractorMetadata(callback, errValue, items);
    return JSI::CreateUndefined();
}

JSIValue AVExtractorReset(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    JSI::SetStringProperty(thisVal, HIDDEN_SOURCE_URL, "");
    return JSI::CreateUndefined();
}

JSIValue AVExtractorRelease(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = ReadIntProperty(thisVal, OPT_INSTANCE_ID);
    if (instanceId > 0) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    }
    return JSI::CreateUndefined();
}

JSIValue BuildAVExtractor(int32_t instanceId)
{
    JSIValue extractor = JSI::CreateObject();
    JSI::SetNumberProperty(extractor, OPT_INSTANCE_ID, static_cast<double>(instanceId));
    JSI::SetStringProperty(extractor, HIDDEN_SOURCE_URL, "");
    JSI::SetNamedProperty(extractor, "setMediaSource", JSI::CreateFunction(AVExtractorSetMediaSource));
    JSI::SetNamedProperty(extractor, "getMediaBaseInfo", JSI::CreateFunction(AVExtractorGetMediaBaseInfo));
    JSI::SetNamedProperty(extractor, "getMediaTrackInfo", JSI::CreateFunction(AVExtractorGetMediaTrackInfo));
    JSI::SetNamedProperty(extractor, "reset", JSI::CreateFunction(AVExtractorReset));
    JSI::SetNamedProperty(extractor, "release", JSI::CreateFunction(AVExtractorRelease));
    return extractor;
}

} // namespace

JSIValue MediaModule::Bootstrap(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    MEDIA_LOGI("[MDK-0604] JS bootstrap enter, argsNum=%d", static_cast<int32_t>(argsNum));
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    std::vector<InstanceInfo> infos;
    int32_t ret = MediaServiceClient::GetInstance().QueryAllInstances(infos);
    MEDIA_LOGI("[MDK-0605] JS bootstrap done, ret=%d count=%d", ret, static_cast<int32_t>(infos.size()));
    ReplyRet(options, thisVal, ret);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::CreateAVPlayer(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    CreateInstance(InstanceType::AV_PLAYER, options, thisVal);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::CreateAVRecorder(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue arg0 = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    if (JSI::ValueIsFunction(arg0)) {
        int32_t instanceId = 0;
        int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_RECORDER, instanceId);
        MEDIA_LOGI("[MDK-0622] JS createAVRecorder(object) ret=%d id=%d", ret, instanceId);
        JSIValue recorder = (ret == MSERR_OK) ? CreateRecorderObject(instanceId) : JSI::CreateUndefined();
        const JSIValue argv[ARGC_ONE] = { recorder };
        JSI::CallFunction(arg0, thisVal, argv, ARGC_ONE);
        JSI::ReleaseValue(recorder);
        if (argsNum == 0) {
            JSI::ReleaseValue(arg0);
        }
        return JSI::CreateUndefined();
    }
    CreateInstance(InstanceType::AV_RECORDER, arg0, thisVal);
    if (argsNum == 0) {
        JSI::ReleaseValue(arg0);
    }
    return JSI::CreateUndefined();
}

JSIValue MediaModule::GetActiveAVRecorder(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue callback = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    std::vector<AVRecordingInfo> infos;
    int32_t ret = MediaServiceClient::GetInstance().QueryAllRecorderLite(infos);
    MEDIA_LOGI("[MDK-0623] JS getActiveAVRecorder ret=%d count=%d", ret, static_cast<int32_t>(infos.size()));
    JSIValue array = JSI::CreateArray(static_cast<uint32_t>(infos.size()));
    for (uint32_t i = 0; i < infos.size(); ++i) {
        JSIValue recorder = CreateRecorderObject(infos[i].instanceId);
        JSI::SetPropertyByIndex(array, i, recorder);
        JSI::ReleaseValue(recorder);
    }
    if (JSI::ValueIsFunction(callback)) {
        const JSIValue argv[ARGC_ONE] = { array };
        JSI::CallFunction(callback, thisVal, argv, ARGC_ONE);
    }
    JSI::ReleaseValue(array);
    if (argsNum == 0) {
        JSI::ReleaseValue(callback);
    }
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderSetAudioProfile(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetThisInstanceId(thisVal);
    const int32_t type = GetIntArg(args, argsNum, 0);
    MEDIA_JS_LOG("setAudioProfile enter id=%d type=%d hasProfile=%d", instanceId, type,
        ((argsNum > 1) && JSI::ValueIsObject(args[1])) ? 1 : 0);
    if ((argsNum > 1) && JSI::ValueIsObject(args[1])) {
        const JSIValue profile = args[1];
        JSIValue codec = JSI::GetNamedProperty(profile, "codecProtocol");
        JSIValue bitRate = JSI::GetNamedProperty(profile, "codecBitrate");
        JSIValue sampleRate = JSI::GetNamedProperty(profile, "sampleRate");
        JSIValue channels = JSI::GetNamedProperty(profile, "channels");
        bool valid = true;
        if (JSI::ValueIsString(codec)) {
            char *codecStr = JSI::ValueToString(codec);
            if (codecStr == nullptr || std::strcmp(codecStr, "audio/mpeg") != 0) {
                valid = false;
            }
            if (codecStr != nullptr) {
                JSI::ReleaseString(codecStr);
            }
        }
        valid = valid && (!JSI::ValueIsNumber(bitRate) || JSI::ValueToNumber(bitRate) > 0) &&
            (!JSI::ValueIsNumber(sampleRate) || JSI::ValueToNumber(sampleRate) == 16000) &&
            (!JSI::ValueIsNumber(channels) || JSI::ValueToNumber(channels) == 1);
        JSI::ReleaseValueList(codec, bitRate, sampleRate, channels);
        if (!valid) {
            ReportRecorderError(instanceId, MSERR_INVALID_VAL, "invalid audio profile");
            return JSI::CreateUndefined();
        }
    }
    int32_t ret = MediaServiceClient::GetInstance().SetAudioProfile(instanceId,
        static_cast<AudioCaptureSourceType>(type));
    ReportRecorderError(instanceId, ret, "setAudioProfile failed");
    return JSI::CreateUndefined();
}

static bool ParseMetadataItem(const JSIValue element, AVMetadataItem &item)
{
    JSIValue keyValue = JSI::GetNamedProperty(element, OPT_KEY);
    JSIValue itemValue = JSI::GetNamedProperty(element, OPT_VALUE);
    if (JSI::ValueIsString(keyValue)) {
        char *key = JSI::ValueToString(keyValue);
        if (key != nullptr) {
            item.keyName = key;
            JSI::ReleaseString(key);
        }
    }
    if (JSI::ValueIsString(itemValue)) {
        char *value = JSI::ValueToString(itemValue);
        if (value != nullptr) {
            item.strValue = value;
            item.isString = true;
            JSI::ReleaseString(value);
        }
    } else if (JSI::ValueIsNumber(itemValue)) {
        item.intValue = static_cast<int32_t>(JSI::ValueToNumber(itemValue));
    }
    JSI::ReleaseValue(keyValue);
    JSI::ReleaseValue(itemValue);
    return !item.keyName.empty();
}

static void ParseMetadataArray(const JSIValue array, std::vector<AVMetadataItem> &items)
{
    uint32_t length = JSI::GetArrayLength(array);
    items.reserve(length);
    for (uint32_t i = 0; i < length; ++i) {
        JSIValue element = JSI::GetPropertyByIndex(array, i);
        if (JSI::ValueIsObject(element)) {
            AVMetadataItem item;
            if (ParseMetadataItem(element, item)) {
                items.push_back(item);
            }
        }
        JSI::ReleaseValue(element);
    }
}

JSIValue MediaModule::RecorderSetMediaInfo(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetThisInstanceId(thisVal);
    std::vector<AVMetadataItem> items;
    if ((argsNum > 0) && JSI::ValueIsArray(args[0])) {
        ParseMetadataArray(args[0], items);
    }
    int32_t ret = MediaServiceClient::GetInstance().SetMediaInfo(instanceId, items);
    ReportRecorderError(instanceId, ret, "setMediaInfo failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderSetFileOutputProfile(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetThisInstanceId(thisVal);
    if ((argsNum < 1) || !JSI::ValueIsObject(args[0])) {
        ReportRecorderError(instanceId, MSERR_INVALID_VAL, "invalid file output profile");
        return JSI::CreateUndefined();
    }
    const JSIValue profile = args[0];
    AVFileOutputProfile outputProfile;
    JSIValue pathValue = JSI::GetNamedProperty(profile, OPT_PATH);
    if (JSI::ValueIsString(pathValue)) {
        char *path = JSI::ValueToString(pathValue);
        if (path != nullptr) {
            outputProfile.outputPath = path;
            JSI::ReleaseString(path);
        }
    }
    JSIValue fileTypeValue = JSI::GetNamedProperty(profile, OPT_FILE_TYPE);
    if (JSI::ValueIsString(fileTypeValue)) {
        char *fileType = JSI::ValueToString(fileTypeValue);
        outputProfile.outputFormat = ToOutputFormat(fileType);
        if (fileType != nullptr) {
            JSI::ReleaseString(fileType);
        }
    }
    JSIValue maxDuration = JSI::GetNamedProperty(profile, OPT_MAX_DURATION);
    JSIValue fragmentInterval = JSI::GetNamedProperty(profile, OPT_FRAGMENT_INTERVAL);
    outputProfile.maxDurationMs = ToInternalMs(maxDuration);
    outputProfile.segmentIntervalMs = ToInternalMs(fragmentInterval);
    JSI::ReleaseValueList(pathValue, fileTypeValue, maxDuration, fragmentInterval);
    if (outputProfile.outputPath.empty() || outputProfile.outputFormat == OHOS::Media::FORMAT_DEFAULT) {
        ReportRecorderError(instanceId, MSERR_INVALID_VAL, "invalid file output profile");
        return JSI::CreateUndefined();
    }
    int32_t ret = MediaServiceClient::GetInstance().setFileOutputProfile(instanceId, outputProfile);
    ReportRecorderError(instanceId, ret, "setFileOutputProfile failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderPrepare(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    int32_t ret = MediaServiceClient::GetInstance().PrepareRecorder(instanceId);
    ReportRecorderError(instanceId, ret, "prepare failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderStart(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    int32_t ret = MediaServiceClient::GetInstance().StartRecorder(instanceId);
    ReportRecorderError(instanceId, ret, "start failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderStop(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    int32_t ret = MediaServiceClient::GetInstance().StopRecorder(instanceId);
    ReportRecorderError(instanceId, ret, "stop failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderReset(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    int32_t ret = MediaServiceClient::GetInstance().ResetRecorder(instanceId);
    ReportRecorderError(instanceId, ret, "reset failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderRelease(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    int32_t ret = MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    ClearAllRecorderCallbacks(instanceId);
    ReportRecorderError(instanceId, ret, "release failed");
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderGetRecordingInfo(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t instanceId = GetThisInstanceId(thisVal);
    AVRecordingInfo info;
    int32_t ret = MediaServiceClient::GetInstance().QueryRecordingInfo(instanceId, info);
    if (ret != MSERR_OK) {
        ReportRecorderError(instanceId, ret, "getRecordingInfo failed");
        return JSI::CreateUndefined();
    }
    std::string ownerUid;
    InstanceInfo instInfo;
    if (MediaServiceClient::GetInstance().QueryInstance(instanceId, instInfo) == MSERR_OK) {
        ownerUid = instInfo.ownerUid;
    }
    return CreateRecordingInfoObject(info, ownerUid);
}

JSIValue MediaModule::RecorderOnStateChange(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetThisInstanceId(thisVal);
    if ((argsNum > 0) && JSI::ValueIsFunction(args[0])) {
        StoreRecorderCallback(instanceId, true, args[0]);
        EnsureRecorderCallback(instanceId);
    }
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderOffStateChange(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t offId = GetThisInstanceId(thisVal);
    ClearRecorderCallback(offId, true);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderOnError(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetThisInstanceId(thisVal);
    if ((argsNum > 0) && JSI::ValueIsFunction(args[0])) {
        StoreRecorderCallback(instanceId, false, args[0]);
        EnsureRecorderCallback(instanceId);
    }
    return JSI::CreateUndefined();
}

JSIValue MediaModule::RecorderOffError(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    (void)args;
    (void)argsNum;
    const int32_t offId = GetThisInstanceId(thisVal);
    ClearRecorderCallback(offId, false);
    return JSI::CreateUndefined();
}

static void ParseThumbnailOptions(const JSIValue options, int64_t& timePointMs, std::string& savePath)
{
    if (JSI::ValueIsUndefined(options)) {
        return;
    }
    JSIValue timeValue = JSI::GetNamedProperty(options, "timePointMs");
    if (JSI::ValueIsNumber(timeValue)) {
        timePointMs = static_cast<int64_t>(JSI::ValueToNumber(timeValue));
        if (timePointMs < 0) {
            timePointMs = 0;
        }
    }
    JSI::ReleaseValue(timeValue);
    JSIValue saveValue = JSI::GetNamedProperty(options, "savePath");
    if (JSI::ValueIsString(saveValue)) {
        savePath = JSI::ValueToString(saveValue);
    }
    JSI::ReleaseValue(saveValue);
}

static void FillThumbnailDescriptor(const JSIValue result, const BufferInfo& bufferInfo,
                                    OHOS::SurfaceBuffer& surfaceBuffer, const std::string& savePath)
{
    HAL_UartDebugPrintf("[MDK-0618] thumbnail frame %dx%d stride=%d mode=%d uvOffset=%d\r\n",
                        static_cast<int32_t>(bufferInfo.width),
                        static_cast<int32_t>(bufferInfo.height),
                        static_cast<int32_t>(bufferInfo.stride),
                        static_cast<int32_t>(bufferInfo.mode),
                        static_cast<int32_t>(bufferInfo.offset));
    JSI::SetNumberProperty(result, "width", static_cast<double>(bufferInfo.width));
    JSI::SetNumberProperty(result, "height", static_cast<double>(bufferInfo.height));
    JSI::SetNumberProperty(result, "stride", static_cast<double>(bufferInfo.stride));
    JSI::SetNumberProperty(result, "mode", static_cast<double>(bufferInfo.mode));
    JSI::SetNumberProperty(result, "uvOffset", static_cast<double>(bufferInfo.offset));
    const uint64_t virAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(bufferInfo.virAddr));
    const uint64_t phyAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(bufferInfo.phyAddr));
    JSI::SetNumberProperty(result, "virAddrLow", static_cast<double>(virAddr & 0xFFFFFFFFULL));
    JSI::SetNumberProperty(result, "virAddrHigh", static_cast<double>((virAddr >> 32) & 0xFFFFFFFFULL));
    JSI::SetNumberProperty(result, "phyAddrLow", static_cast<double>(phyAddr & 0xFFFFFFFFULL));
    JSI::SetNumberProperty(result, "phyAddrHigh", static_cast<double>((phyAddr >> 32) & 0xFFFFFFFFULL));
    if (!savePath.empty()) {
        int32_t dumpRet = OHOS::Media::DumpSurfaceBufferToFile(surfaceBuffer, savePath.c_str());
        JSI::SetNumberProperty(result, "dumpRet", static_cast<double>(dumpRet));
        HAL_UartDebugPrintf("[MDK-0617] thumbnail dump ret=%d path=%s\r\n", dumpRet, savePath.c_str());
        MEDIA_LOGI("[MDK-0617] JS createAVExtractor dump ret=%d path=%s", dumpRet, savePath.c_str());
    }
}

static bool ReadFrameFromSurfaceBuffer(OHOS::SurfaceBuffer& surfaceBuffer, BufferInfo& bufferInfo)
{
    GraphicFrame view = GraphicFrame();
    if (surfaceBuffer.GetFrame(view) != 0 || view.chunkCount < 1) {
        MEDIA_LOGE("[MDK-0615] get frame fail");
        return false;
    }
    bufferInfo = BufferInfo{};
    bufferInfo.rect = {0, 0, static_cast<int16_t>(view.width - 1),
                       static_cast<int16_t>(view.height - 1)};
    bufferInfo.width = static_cast<uint16_t>(view.width);
    bufferInfo.height = static_cast<uint16_t>(view.height);
    bufferInfo.stride = view.chunks[0].stride;
    bufferInfo.mode = ColorMode::YUV420SP;
    bufferInfo.phyAddr = reinterpret_cast<void*>(static_cast<uintptr_t>(view.chunks[0].phyAddr));
    bufferInfo.virAddr = view.chunks[0].virAddr;
    bufferInfo.compressMode = COMPRESS_MODE_NONE;
    bufferInfo.attr = nullptr;
    const uint32_t uvHeight = (view.height + 1U) / 2U;
    const uint32_t uvSize = view.chunks[0].stride * uvHeight;
    uint32_t uvOffset = bufferInfo.stride * bufferInfo.height;
    if (view.chunks[0].size >= uvSize) {
        uvOffset = view.chunks[0].size - uvSize;
    }
    bufferInfo.offset = static_cast<decltype(bufferInfo.offset)>(uvOffset);
    return true;
}

// Runs thumbnail extraction on an instance with media info already queried and fills result.
static int32_t RunThumbnailOnExtractor(const JSIValue result, int32_t instanceId, const std::string& url,
                                       int64_t timePointMs, const std::string& savePath)
{
    HAL_UartDebugPrintf("[MDK-0615] thumbnail enter id=%d t=%lldms path=%s\r\n",
                        instanceId, static_cast<long long>(timePointMs), url.c_str());
    MEDIA_LOGI("[MDK-0615] JS createAVExtractor thumbnail enter, id=%d path=%s t=%lld",
               instanceId, url.c_str(), static_cast<long long>(timePointMs));
    int32_t initRet = MediaServiceClient::GetInstance().InitExtractor(instanceId, url,
        OHOS::Media::ExtractMode::META_AND_THUMBNAIL);
    HAL_UartDebugPrintf("[MDK-0619] thumbnail init ret=%d id=%d\r\n", initRet, instanceId);
    int32_t thumbRet = initRet;
    if (thumbRet == MSERR_ALREADY_EXISTS) {
        thumbRet = MSERR_OK;
    }
    OHOS::SurfaceBuffer* surfaceBuffer = nullptr;
    if (thumbRet == MSERR_OK) {
        thumbRet = MediaServiceClient::GetInstance().ExtractThumbnail(instanceId, timePointMs,
                                                                     surfaceBuffer);
    }
    HAL_UartDebugPrintf("[MDK-0616] thumbnail done id=%d ret=%d\r\n", instanceId, thumbRet);
    MEDIA_LOGI("[MDK-0616] JS createAVExtractor thumbnail done, id=%d ret=%d", instanceId, thumbRet);
    if (thumbRet == MSERR_OK && surfaceBuffer != nullptr) {
        BufferInfo bufferInfo;
        if (!ReadFrameFromSurfaceBuffer(*surfaceBuffer, bufferInfo)) {
            thumbRet = OHOS::Media::MSERR_INVALID_PARAM;
        } else {
            FillThumbnailDescriptor(result, bufferInfo, *surfaceBuffer, savePath);
        }
    } else if (thumbRet == MSERR_OK) {
        thumbRet = OHOS::Media::MSERR_INTERNAL;
    }
    if (surfaceBuffer != nullptr) {
        (void)OHOS::SurfaceBuffer::DestroySurfaceBuffer(surfaceBuffer);
    }
    return thumbRet;
}

static void CreateExtractorWithCallback(const JSIValue callback)
{
    int32_t instanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, instanceId);
    JSIValue arg = JSI::CreateUndefined();
    if (ret == MSERR_OK) {
        arg = BuildAVExtractor(instanceId);
    } else {
        MEDIA_LOGE("[MDK-0612] createAVExtractor failed ret=%d", ret);
    }
    JSIValue thisArg = JSI::CreateUndefined();
    JSI::CallFunction(callback, thisArg, &arg, 1);
    JSI::ReleaseValue(thisArg);
    JSI::ReleaseValue(arg);
}

static JSIValue BuildExtractorInfoResult(int32_t ret, int32_t instanceId,
                                         const OHOS::Media::MediaInfo &info)
{
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(instanceId));
    JSI::SetStringProperty(result, "fileType", info.format.c_str());
    JSI::SetNumberProperty(result, "duration", static_cast<double>(info.duration));
    JSI::SetNumberProperty(result, "bitRate", static_cast<double>(info.bitrate));
    JSI::SetNumberProperty(result, "fileSize", static_cast<double>(info.fileSize));
    SetExtractorTrackProps(result, info);
    return result;
}

static void ReplyExtractorWithThumbnail(const JSIValue options, const JSIValue thisVal,
                                        int32_t instanceId, const std::string &url,
                                        const OHOS::Media::MediaInfo &info)
{
    JSIValue result = BuildExtractorInfoResult(MSERR_OK, instanceId, info);
    int64_t timePointMs = 0;
    std::string savePath;
    ParseThumbnailOptions(options, timePointMs, savePath);
    int32_t thumbRet = RunThumbnailOnExtractor(result, instanceId, url, timePointMs, savePath);
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(thumbRet));
    if (thumbRet != MSERR_OK) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    }

    NotifyCallbacks(options, thisVal, result, thumbRet == MSERR_OK);
    JSI::ReleaseValue(result);
}

static void CreateExtractorByUrl(const JSIValue options, const JSIValue thisVal, const std::string &url)
{
    int32_t instanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, instanceId);
    if (ret != MSERR_OK) {
        ReplyResult(options, thisVal, ret, 0);
        return;
    }
    OHOS::Media::MediaInfo info;
    ret = OHOS::Media::MediaClient::GetInstance().GetMediaInfo(instanceId, url, info);
    if (ret != MSERR_OK) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
        ReplyResult(options, thisVal, ret, 0);
        return;
    }
    MEDIA_LOGI("[MDK-0612] JS createAVExtractor info fmt=%s dur=%lld bitrate=%lld fileSize=%lld",
               info.format.c_str(), static_cast<long long>(info.duration),
               static_cast<long long>(info.bitrate), static_cast<long long>(info.fileSize));
    ReplyExtractorWithThumbnail(options, thisVal, instanceId, url, info);
}

JSIValue MediaModule::CreateAVExtractor(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const bool hasArgs = (args != nullptr) && (argsNum > 0);
    // createAVExtractor(callback) -> callback(AVExtractor)
    if (hasArgs && JSI::ValueIsFunction(args[0])) {
        CreateExtractorWithCallback(args[0]);
        return JSI::CreateUndefined();
    }
    // Legacy call form: createAVExtractor(url, options)
    JSIValue options = hasArgs ? args[0] : JSI::CreateUndefined();
    const std::string url = ParseExtractorUrl(args, argsNum, options);
    if (url.empty()) {
        ReplyResult(options, thisVal, MSERR_INVALID_VAL, 0);
        return JSI::CreateUndefined();
    }
    CreateExtractorByUrl(options, thisVal, url);
    return JSI::CreateUndefined();
}

int32_t GetInstanceIdFromOptions(const JSIValue options)
{
    if (JSI::ValueIsUndefined(options)) {
        return 0;
    }
    return static_cast<int32_t>(JSI::GetNumberProperty(options, OPT_INSTANCE_ID));
}

JSIValue MediaModule::Release(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    int32_t instanceId = GetInstanceIdFromOptions(options);
    MEDIA_LOGI("[MDK-0606] JS release instance=%d", instanceId);
    int32_t ret = MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    ReplyRet(options, thisVal, ret);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::Stop(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    int32_t instanceId = GetInstanceIdFromOptions(options);
    MEDIA_LOGI("[MDK-0609] JS stop instance=%d", instanceId);
    int32_t ret = MediaServiceClient::GetInstance().StopRecorder(instanceId);
    ReplyRet(options, thisVal, ret);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::Reset(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    int32_t instanceId = GetInstanceIdFromOptions(options);
    MEDIA_LOGI("[MDK-060a] JS reset instance=%d", instanceId);
    int32_t ret = MediaServiceClient::GetInstance().ResetRecorder(instanceId);
    ReplyRet(options, thisVal, ret);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::Query(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    int32_t instanceId = GetInstanceIdFromOptions(options);
    InstanceInfo info;
    int32_t ret = MediaServiceClient::GetInstance().QueryInstance(instanceId, info);
    MEDIA_LOGI("[MDK-0609] JS query done, id=%d ret=%d type=%d state=%d",
               instanceId, ret, static_cast<int32_t>(info.type), info.state);

    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(info.instanceId));
        JSI::SetNumberProperty(result, "state", static_cast<double>(info.state));
        JSI::SetNumberProperty(result, "isBackground", info.isBackground ? 1 : 0));
    }
    NotifyCallbacks(options, thisVal, result, ret == MSERR_OK);
    JSI::ReleaseValue(result);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::QueryAll(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    std::vector<InstanceInfo> infos;
    int32_t ret = MediaServiceClient::GetInstance().QueryAllInstances(infos);
    MEDIA_LOGI("[MDK-0611] JS queryAll done, ret=%d count=%d", ret, static_cast<int32_t>(infos.size()));

    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSI::SetNumberProperty(result, "count", static_cast<double>(infos.size()));
        std::string ids;
        for (const auto& info : infos) {
            if (!ids.empty()) {
                ids.append(",");
            }
            ids.append(std::to_string(info.instanceId));
        }
        JSI::SetStringProperty(result, "instanceIds", ids.c_str());
    }
    NotifyCallbacks(options, thisVal, result, ret == MSERR_OK);
    JSI::ReleaseValue(result);
    return JSI::CreateUndefined();
}

void InitMediaModule(JSIValue exports)
{
    MEDIA_LOGI("[MDK-0600] InitMediaModule enter");
    JSI::SetModuleAPI(exports, "bootstrap", MediaModule::Bootstrap);
    JSI::SetModuleAPI(exports, "createAVPlayer", MediaModule::CreateAVPlayer);
    JSI::SetModuleAPI(exports, "createAVRecorder", MediaModule::CreateAVRecorder);
    JSI::SetModuleAPI(exports, "getActiveAVRecorder", MediaModule::GetActiveAVRecorder);
    JSI::SetModuleAPI(exports, "createAVExtractor", MediaModule::CreateAVExtractor);
    JSI::SetModuleAPI(exports, "release", MediaModule::Release);
    JSI::SetModuleAPI(exports, "stop", MediaModule::Stop);
    JSI::SetModuleAPI(exports, "reset", MediaModule::Reset);
    JSI::SetModuleAPI(exports, "query", MediaModule::Query);
    JSI::SetModuleAPI(exports, "queryAll", MediaModule::QueryAll);
    MEDIA_LOGI("[MDK-0612] JS InitMediaModule done");
}

} // namespace ACELite
} // namespace OHOS

extern "C" int32_t JsStopRecorderLiteForSelftest(int32_t instanceId)
{
    return OHOS::Media::MediaServiceClient::GetInstance().StopRecorder(instanceId);
}

extern "C" int32_t JsResetRecorderLiteForSelftest(int32_t instanceId)
{
    return OHOS::Media::MediaServiceClient::GetInstance().ResetRecorder(instanceId);
}