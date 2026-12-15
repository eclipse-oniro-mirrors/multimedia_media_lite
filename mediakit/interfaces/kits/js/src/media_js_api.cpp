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
#include <map>
#include <string>
#include <vector>

#include "media_errors.h"
#include "media_log.h"
#include "media_client.h"
#include "media_service.h"

// SR20260920846006 visual verification helper: optional BMP dump for
// extractThumbnail savePath (header-only, inline implementation).
#include "bmp_dump.h"

namespace OHOS {
namespace ACELite {

using OHOS::Media::InstanceInfo;
using OHOS::Media::InstanceType;
using OHOS::Media::MediaServiceClient;
using OHOS::Media::MSERR_INSTANCE_NOT_FOUND;
using OHOS::Media::MSERR_INVALID_VAL;
using OHOS::Media::MSERR_OK;
using OHOS::Media::MSERR_ALREADY_EXISTS;
using OHOS::Media::MSERR_INSTANCE_BUSY;

namespace {

constexpr char OPT_INSTANCE_ID[] = "instanceId";
constexpr char OPT_RET[] = "ret";
constexpr char OPT_TYPE[] = "type";
constexpr char OPT_STATE[] = "state";
constexpr char OPT_MEDIA_ID[] = "mediaId";

// Invokes the success/fail/complete callbacks carried by the options object.
// `result` is passed to success/fail and complete; the caller keeps ownership.
void NotifyCallbacks(const JSIValue options, const JSIValue thisVal, const JSIValue result)
{
    if (JSI::ValueIsUndefined(options)) {
        MEDIA_LOGI("[MDK-0601] JS callback skip, options undefined");
        return;
    }
    JSIValue success = JSI::GetNamedProperty(options, CB_SUCCESS);
    JSIValue fail = JSI::GetNamedProperty(options, CB_FAIL);
    JSIValue complete = JSI::GetNamedProperty(options, CB_COMPLETE);
    const JSIValue argv[ARGC_ONE] = { result };
    if (JSI::ValueIsFunction(success)) {
        JSI::CallFunction(success, thisVal, argv, ARGC_ONE);
    } else if (JSI::ValueIsFunction(fail)) {
        JSI::CallFunction(fail, thisVal, argv, ARGC_ONE);
    }
    if (JSI::ValueIsFunction(complete)) {
        JSI::CallFunction(complete, thisVal, argv, ARGC_ONE);
    }
    JSI::ReleaseValueList(success, fail, complete);
}

// Builds { ret: <code> } (and instanceId when available) and dispatches it.
void ReplyResult(const JSIValue options, const JSIValue thisVal, int32_t ret, int32_t instanceId)
{
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(instanceId));
    }
    NotifyCallbacks(options, thisVal, result);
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

// Dispatches { ret: <code> } without an instanceId (bootstrap / global ops).
void ReplyRet(const JSIValue options, const JSIValue thisVal, int32_t ret)
{
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    NotifyCallbacks(options, thisVal, result);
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

// 模块级媒体源表：createAVMediaSource 生成 id，后续接口以 id 引用。
struct JsMediaSource {
    std::string uri;
    uint32_t disabledMask = 0;
};

// 解析 createAVExtractor 的 url 入参，兼容 (url, options) 与 ({ url, ... })
// 两种调用形式；options 按需切换到 args[1]。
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

// 将 MediaInfo 的视频/音频轨属性填充到 JS 结果对象。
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
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    CreateInstance(InstanceType::AV_RECORDER, options, thisVal);
    return JSI::CreateUndefined();
}

// AVExtractor 对外唯一入口，调用形式:
//   createAVExtractor(url, { success, fail, complete })
//   createAVExtractor({ url, success, fail, complete })
//     -> success 参数: { ret, instanceId, fileType, duration, bitRate, fileSize,
//                        width, height, fps, videoCodecName,
//                        audioSampleRate, audioChannels, audioCodecName }
// 内部完成实例创建与媒体基本属性查询（MSG_GET_MEDIA_INFO 直通链路）。

// 从 options 解析缩略图参数 timePointMs / savePath（缺省 0ms / 不落盘）。
static void ParseThumbnailOptions(const JSIValue options, int64_t& timePointMs, std::string& savePath)
{
    if (JSI::ValueIsUndefined(options)) {
        return;
    }
    JSIValue timeValue = JSI::GetNamedProperty(options, "timePointMs");
    if (JSI::ValueIsNumber(timeValue)) {
        timePointMs = static_cast<int64_t>(JSI::ValueToNumber(timeValue));
    }
    JSI::ReleaseValue(timeValue);
    JSIValue saveValue = JSI::GetNamedProperty(options, "savePath");
    if (JSI::ValueIsString(saveValue)) {
        savePath = JSI::ValueToString(saveValue);
    }
    JSI::ReleaseValue(saveValue);
}

// 将帧描述符写入 result；savePath 非空时同时落盘 BMP。64 位地址超过
// JS Number 安全整数范围(2^53-1)，拆高低 32 位传递避免精度丢失。
static void FillThumbnailDescriptor(const JSIValue result, const BufferInfo& bufferInfo,
                                    const std::string& savePath)
{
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
        int32_t dumpRet = OHOS::Media::DumpBufferInfoToFile(bufferInfo, savePath.c_str());
        JSI::SetNumberProperty(result, "dumpRet", static_cast<double>(dumpRet));
        MEDIA_LOGI("[MDK-0617] JS createAVExtractor dump ret=%d path=%s", dumpRet, savePath.c_str());
    }
}

// 在已查询过媒体属性的实例上执行缩略图提取并填充 result。
static int32_t RunThumbnailOnExtractor(const JSIValue result, int32_t instanceId, const std::string& url,
                                       int64_t timePointMs, const std::string& savePath)
{
    if (timePointMs < 0) {
        return OHOS::Media::MSERR_INVALID_PARAM;
    }
    MEDIA_LOGI("[MDK-0615] JS createAVExtractor thumbnail enter, id=%d path=%s t=%lld",
               instanceId, url.c_str(), static_cast<long long>(timePointMs));
    int32_t thumbRet = MediaServiceClient::GetInstance().InitExtractor(instanceId, url,
        OHOS::Media::ExtractMode::META_AND_THUMBNAIL);
    if (thumbRet == MSERR_ALREADY_EXISTS) {
        thumbRet = MSERR_OK;
    }
    BufferInfo bufferInfo;
    if (thumbRet == MSERR_OK) {
        thumbRet = MediaServiceClient::GetInstance().ExtractThumbnail(instanceId, timePointMs, bufferInfo);
    }
    MEDIA_LOGI("[MDK-0616] JS createAVExtractor thumbnail done, id=%d ret=%d", instanceId, thumbRet);
    if (thumbRet == MSERR_OK) {
        FillThumbnailDescriptor(result, bufferInfo, savePath);
    }
    return thumbRet;
}

JSIValue MediaModule::CreateAVExtractor(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const bool hasArgs = (args != nullptr) && (argsNum > 0);
    JSIValue options = hasArgs ? args[0] : JSI::CreateUndefined();
    const std::string url = ParseExtractorUrl(args, argsNum, options);
    if (url.empty()) {
        ReplyResult(options, thisVal, MSERR_INVALID_VAL, 0);
        return JSI::CreateUndefined();
    }

    int32_t instanceId = 0;
    int32_t ret = MediaServiceClient::GetInstance().CreateInstance(InstanceType::AV_EXTRACTOR, instanceId);
    if (ret != MSERR_OK) {
        ReplyResult(options, thisVal, ret, 0);
        return JSI::CreateUndefined();
    }
    OHOS::Media::MediaInfo info;
    ret = OHOS::Media::MediaClient::GetInstance().GetMediaInfo(instanceId, url, info);
    if (ret != MSERR_OK) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
        ReplyResult(options, thisVal, ret, 0);
        return JSI::CreateUndefined();
    }

    MEDIA_LOGI("[MDK-0612] JS createAVExtractor info fmt=%s dur=%lld bitrate=%lld fileSize=%lld",
               info.format.c_str(), static_cast<long long>(info.duration),
               static_cast<long long>(info.bitrate), static_cast<long long>(info.fileSize));

    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(instanceId));
    JSI::SetStringProperty(result, "fileType", info.format.c_str());
    JSI::SetNumberProperty(result, "duration", static_cast<double>(info.duration));
    JSI::SetNumberProperty(result, "bitRate", static_cast<double>(info.bitrate));
    JSI::SetNumberProperty(result, "fileSize", static_cast<double>(info.fileSize));
    SetExtractorTrackProps(result, info);

    // SR20260920846006: GetMediaInfo 成功后，在同一实例上直接提取缩略图。
    // GetMediaInfo 走独立的 FFmpeg 元数据引擎，不改变缩略图会话状态，
    // 因此此处 init 缩略图会话是安全的。
    int64_t timePointMs = 0;
    std::string savePath;
    ParseThumbnailOptions(options, timePointMs, savePath);
    int32_t thumbRet = RunThumbnailOnExtractor(result, instanceId, url, timePointMs, savePath);
    // 缩略图失败（参数非法 / 格式超限 / 解码失败）：ret 反映缩略图错误码，
    // 实例立即释放，避免残留占用单实例名额。媒体属性字段仍然保留在
    // result 中供调用方参考。
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(thumbRet));
    if (thumbRet != MSERR_OK) {
        (void)MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    }

    NotifyCallbacks(options, thisVal, result);
    JSI::ReleaseValue(result);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::Release(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetIntArg(args, argsNum, 0);
    const JSIValue options = (argsNum > 1) ? args[1] : JSI::CreateUndefined();
    MEDIA_LOGI("[MDK-0606] JS release enter, id=%d", instanceId);
    int32_t ret = MediaServiceClient::GetInstance().ReleaseInstance(instanceId);
    MEDIA_LOGI("[MDK-0607] JS release done, id=%d ret=%d", instanceId, ret);
    ReplyResult(options, thisVal, ret, instanceId);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::Query(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const int32_t instanceId = GetIntArg(args, argsNum, 0);
    const JSIValue options = (argsNum > 1) ? args[1] : JSI::CreateUndefined();
    InstanceInfo info;
    MEDIA_LOGI("[MDK-0608] JS query enter, id=%d", instanceId);
    int32_t ret = MediaServiceClient::GetInstance().QueryInstance(instanceId, info);
    MEDIA_LOGI("[MDK-0609] JS query done, id=%d ret=%d type=%d state=%d",
               instanceId, ret, static_cast<int32_t>(info.type), info.state);
 
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSI::SetNumberProperty(result, OPT_INSTANCE_ID, static_cast<double>(info.instanceId));
        JSI::SetNumberProperty(result, OPT_TYPE, static_cast<double>(info.type));
        JSI::SetNumberProperty(result, OPT_STATE, static_cast<double>(info.state));
    }
    NotifyCallbacks(options, thisVal, result);
    JSI::ReleaseValue(result);
    return JSI::CreateUndefined();
}

JSIValue MediaModule::QueryAll(const JSIValue thisVal, const JSIValue *args, uint8_t argsNum)
{
    const JSIValue options = (argsNum > 0) ? args[0] : JSI::CreateUndefined();
    std::vector<InstanceInfo> infos;
    MEDIA_LOGI("[MDK-0610] JS queryAll enter, argsNum=%d", static_cast<int32_t>(argsNum));
    int32_t ret = MediaServiceClient::GetInstance().QueryAllInstances(infos);
    MEDIA_LOGI("[MDK-0611] JS queryAll done, ret=%d count=%d", ret, static_cast<int32_t>(infos.size()));
 
    JSIValue result = JSI::CreateObject();
    JSI::SetNumberProperty(result, OPT_RET, static_cast<double>(ret));
    if (ret == MSERR_OK) {
        JSIValue array = JSI::CreateArray(static_cast<uint32_t>(infos.size()));
        for (size_t i = 0; i < infos.size(); i++) {
            JSIValue item = JSI::CreateObject();
            JSI::SetNumberProperty(item, OPT_INSTANCE_ID, static_cast<double>(infos[i].instanceId));
            JSI::SetNumberProperty(item, OPT_TYPE, static_cast<double>(infos[i].type));
            JSI::SetNumberProperty(item, OPT_STATE, static_cast<double>(infos[i].state));
            JSI::SetPropertyByIndex(array, static_cast<uint32_t>(i), item);
            JSI::ReleaseValue(item);
        }
        JSI::SetNamedProperty(result, "instances", array);
        JSI::ReleaseValue(array);
    }
    NotifyCallbacks(options, thisVal, result);
    JSI::ReleaseValue(result);
    return JSI::CreateUndefined();
}

void InitMediaModule(JSIValue exports)
{
    MEDIA_LOGI("[MDK-0600] JS InitMediaModule enter, register ohos.media");
    JSI::SetModuleAPI(exports, "bootstrap", MediaModule::Bootstrap);
    JSI::SetModuleAPI(exports, "createAVPlayer", MediaModule::CreateAVPlayer);
    JSI::SetModuleAPI(exports, "createAVRecorder", MediaModule::CreateAVRecorder);
    JSI::SetModuleAPI(exports, "createAVExtractor", MediaModule::CreateAVExtractor);
    JSI::SetModuleAPI(exports, "release", MediaModule::Release);
    JSI::SetModuleAPI(exports, "query", MediaModule::Query);
    JSI::SetModuleAPI(exports, "queryAll", MediaModule::QueryAll);
    MEDIA_LOGI("[MDK-0612] JS InitMediaModule done");
}

} // namespace ACELite
} // namespace OHOS