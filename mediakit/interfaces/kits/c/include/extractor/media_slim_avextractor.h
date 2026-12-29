/*
 * Copyright (C) 2026-2027 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/**
 * @file media_slim_avextractor.h
 * @brief 轻量媒体组件（mediaslim）媒体提取器 C 接口定义。
 *
 * 对应 JS 接口：@ohos.multimedia.media.slim 中的 AVExtractor。
 * syscap：SystemCapability.Multimedia.Media.Slim
 *
 * 生命周期：
 *   MediaSlim_AVExtractor_Create()
 *     -> MediaSlim_AVExtractor_SetMediaSource()
 *     -> MediaSlim_AVExtractor_GetMediaBaseInfo() / GetFrameByTime()
 *     -> MediaSlim_AVExtractor_Reset()
 *     -> MediaSlim_AVExtractor_Release()
 */

#ifndef MEDIA_SLIM_AVEXTRACTOR_H
#define MEDIA_SLIM_AVEXTRACTOR_H

#include "media_slim_common.h"
#include "media_slim_avsource.h"
#include "media_slim_format.h"
#include "surface_buffer.h"

typedef OHOS::SurfaceBuffer Surface_Buffer;

#ifdef __cplusplus
extern "C" {
#endif
/* ========================================================================== */
/* 结构体及枚举                                                                 */
/* ========================================================================== */
/** @brief 提取器不透明句柄，对应 JS 接口 AVExtractor。 */
typedef struct MediaSlim_AVExtractor MediaSlim_AVExtractor;

/**
 * @brief 媒体基本属性信息回调，对应 Callback<string>。
 * @param result 执行结果。可能的取值：
 *     - MEDIA_SLIM_AVERR_OK (0)： 执行成功。
 *     - MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR (37100003)：内部执行出错。
 *     - MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT (37100007)：不支持当前媒体资源格式。
 * @param data 返回的媒体基本属性信息集合。
 * @param userData 用户上下文。
 */
typedef void (*MediaSlim_AVExtractor_MediaBaseInfoCallback)(
    MediaSlimErrorCode result, MediaSlim_Format *data, void *userData);

/**
 * @brief 播放内容切换回调，对应 Callback<string>。
 * @param result 执行结果。可能的取值：
 *     - MEDIA_SLIM_AVERR_OK (0)： 执行成功。
 *     - MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR (37100003)：内部执行出错。
 *     - MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT (37100007)：不支持当前媒体资源格式。
 * @param frame 帧信息。
 * @param userData 用户上下文。
 */
typedef void (*MediaSlim_AVExtractor_FrameInfoCallback)(
    MediaSlimErrorCode result, Surface_Buffer* frame, void *userData);
/* ========================================================================== */
/* 接口定义                                                                    */
/* ========================================================================== */
/**
 * @brief 创建 AVExtractor 实例，对应 JS 函数 createAVExtractor()。
 *
 * 应用可创建的实例数取决于设备；达到上限时系统会自动回收最早的实例。
 *
 * @return 创建成功返回实例指针，否则返回空（如内存不足，对应 MEDIA_SLIM_AVERR_NO_MEMORY 37100005）。
 */
MediaSlim_AVExtractor* MediaSlim_AVExtractor_Create( );

/**
 * @brief 设置要抽取的媒体源，对应 JS 方法 AVExtractor.setMediaSource()。
 * @param extractor 提取器句柄。
 * @param url 媒体源路径，必须为本地文件路径。
 * @return 错误码。可能取值：
 *     - MEDIA_SLIM_AVERR_INVALID_PARAM (37100001)：参数值错误，仅支持本地文件抽取。
 *     - MEDIA_SLIM_AVERR_SESSION_NOT_EXIST (37100002)：会话不存在。
 */
MediaSlimErrorCode MediaSlim_AVExtractor_SetMediaSource(MediaSlim_AVExtractor *extractor, MediaSlim_AVSource *source);

/**
 * @brief 获取媒体源元信息集合，对应 JS 方法 AVExtractor.getMediaBaseInfo()。
 *
 * 须在 MediaSlim_ExtractorSetMediaSource() 之后调用，用于提取封装格式、时长、
 * 创建时间与地点等信息。
 *
 * @param extractor 提取器句柄。
 * @param callback  返回元数据集合的回调函数。
 * @param userData  应用传入的句柄，用于识别请求序号。
 * @return 错误码。可能取值：
 *     - MEDIA_SLIM_AVERR_SESSION_NOT_EXIST (37100002)：会话不存在。
 *     - MEDIA_SLIM_AVERR_ILLEGAL_STATE (37100004)：非法状态，需先调用 SetMediaSource()。
 */
MediaSlimErrorCode MediaSlim_AVExtractor_GetMediaBaseInfo(
    MediaSlim_AVExtractor *extractor, MediaSlim_AVExtractor_MediaBaseInfoCallback callback, void *userData);

/**
 * @brief 获取指定时间点的帧图像，对应 JS 方法 AVExtractor.getFramebyTime()。
 *
 * 须在 MediaSlim_ExtractorSetMediaSource() 之后调用。
 * 当前输出的图像为指定时间点所在 GOP 的关键帧。
 *
 * @param extractor 提取器句柄。
 * @param timeMs 指定的时间点，单位 ms。
 * @param callback  返回帧数据的回调函数。
 * @param userData  应用传入的句柄，用于识别请求序号。
 * @return 错误码。可能取值：
 *     - MEDIA_SLIM_AVERR_SESSION_NOT_EXIST (37100002)：会话不存在。
 *     - MEDIA_SLIM_AVERR_ILLEGAL_STATE (37100004)：非法状态，需先调用 SetMediaSource()。
 */
MediaSlimErrorCode MediaSlim_AVExtractor_GetFrameByTime(
    MediaSlim_AVExtractor *extractor, int32_t timeMs, MediaSlim_AVExtractor_FrameInfoCallback callback, void *userData);

/**
 * @brief 重置提取器，对应 JS 方法 AVExtractor.reset()。
 *
 * 重置后可重新设置媒体源、提取元数据及视频帧。
 *
 * @param extractor 提取器句柄。
 * @return 错误码。可能取值：
 *     - MEDIA_SLIM_AVERR_SESSION_NOT_EXIST (37100002)：会话不存在。
 */
MediaSlimErrorCode MediaSlim_AVExtractor_Reset(MediaSlim_AVExtractor *extractor);

/**
 * @brief 释放提取器及其资源，对应 JS 方法 AVExtractor.release()。
 *
 * 调用后请勿再使用该句柄。
 *
 * @param extractor 提取器句柄。
 * @return 错误码。
 */
MediaSlimErrorCode MediaSlim_AVExtractor_Release(MediaSlim_AVExtractor *extractor);

/**
 * @brief 读取帧缓冲的几何信息，对应图形栈 SurfaceBuffer 的帧描述。
 *
 * 读取 MediaSlim_AVExtractor_FrameInfoCallback 回调返回的帧句柄。
 *
 * @param frame 帧缓冲句柄。
 * @param width 出参，帧宽度（像素）。
 * @param height 出参，帧高度（像素）。
 * @param stride 出参，行跨度（字节）。
 * @param virAddr 出参，帧虚拟地址。
 * @return 错误码。可能取值：
 *     - MEDIA_SLIM_AVERR_INVALID_PARAM (37100001)：参数值错误。
 *     - MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR (37100003)：内部执行出错。
 */
MediaSlimErrorCode MediaSlim_SurfaceBuffer_GetFrameDesc(Surface_Buffer *frame,
    uint32_t *width, uint32_t *height, uint32_t *stride, void **virAddr);

/**
 * @brief 释放帧缓冲，调用后请勿再使用该句柄。
 *
 * @param frame 帧缓冲句柄。
 */
void MediaSlim_SurfaceBuffer_Destroy(Surface_Buffer *frame);

#ifdef __cplusplus
}
#endif

#endif /* MEDIA_SLIM_AVEXTRACTOR_H */
