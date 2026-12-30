/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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
 * @file media_slim_common.h
 * @brief 轻量媒体组件（mediaslim）公共 C 接口定义。
 *
 * 本文件定义 AVPlayer / AVRecorder / AVExtractor 共用的错误码、枚举、
 * 结构体、回调类型以及媒体源（AVMediaSource）操作接口。
 *
 * 对应 JS 接口：@ohos.multimedia.media.slim
 * syscap：SystemCapability.Multimedia.Media.Slim
 */

#ifndef MEDIA_SLIM_COMMON_H
#define MEDIA_SLIM_COMMON_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MEDIA_SLIM_API
#define MEDIA_SLIM_API
#endif

/* ========================================================================== */
/* 错误码                                                                      */
/* ========================================================================== */

/**
 * @brief 媒体组件错误码，对应 JS 枚举 AVErrorCode。
 */
typedef enum MediaSlimErrorCode {
    MEDIA_SLIM_AVERR_OK                        = 0,       /**< 执行成功。 */
    MEDIA_SLIM_AVERR_INVALID_PARAM             = 37100001, /**< 参数值错误。 */
    MEDIA_SLIM_AVERR_SESSION_NOT_EXIST         = 37100002, /**< 会话不存在。 */
    MEDIA_SLIM_AVERR_UNSPECIFIED_ERROR         = 37100003, /**< 内部执行出错。 */
    MEDIA_SLIM_AVERR_ILLEGAL_STATE             = 37100004, /**< 非法的状态。 */
    MEDIA_SLIM_AVERR_NO_MEMORY                 = 37100005, /**< 内存不足。 */
    MEDIA_SLIM_AVERR_OPERATION_TIMEOUT         = 37100006, /**< 请求超时。 */
    MEDIA_SLIM_AVERR_UNSUPPORTED_FORMAT        = 37100007, /**< 不支持当前媒体资源格式。 */
    MEDIA_SLIM_AVERR_NETWORK_UNAVAILABLE       = 37101001, /**< 网络不可用。 */
    MEDIA_SLIM_AVERR_NETWORK_CONNECTION_FAILED = 37101002, /**< 网络链接失败。 */
    MEDIA_SLIM_AVERR_SECURE_CONNECTION_NEEDED  = 37101003, /**< 需要安全链接。 */
    MEDIA_SLIM_AVERR_RESOURCE_NOT_FOUND        = 37101004, /**< 访问的资源找不到。 */
    MEDIA_SLIM_AVERR_ASSET_ACCESS_DENIED       = 37101005, /**< 对资源的访问被拒绝。 */
    MEDIA_SLIM_AVERR_NO_DISK                   = 37101006, /**< 磁盘空间不足。 */
    MEDIA_SLIM_AVERR_DECOMPOSITOR_FAILED       = 37102001, /**< 媒体数据解析失败。 */
    MEDIA_SLIM_AVERR_COMPOSITOR_FAILED         = 37102002, /**< 媒体数据封装失败。 */
    MEDIA_SLIM_AVERR_DECODER_NOT_FOUND         = 37102003, /**< 找不到对应的解码器。 */
    MEDIA_SLIM_AVERR_DECODER_UNAVAILABLE       = 37102004, /**< 解码器资源不足。 */
    MEDIA_SLIM_AVERR_DECODER_INIT_FAILED       = 37102005, /**< 解码器初始化失败。 */
    MEDIA_SLIM_AVERR_DECODER_RUNTIME_FAILED    = 37102006, /**< 解码器运行出错。 */
    MEDIA_SLIM_AVERR_ENCODER_NOT_FOUND         = 37102007, /**< 找不到对应的编码器。 */
    MEDIA_SLIM_AVERR_ENCODER_UNAVAILABLE       = 37102008, /**< 编码器资源不足。 */
    MEDIA_SLIM_AVERR_ENCODER_INIT_FAILED       = 37102009, /**< 编码器初始化失败。 */
    MEDIA_SLIM_AVERR_ENCODER_RUNTIME_FAILED = 37102010       /**< 编码器运行出错。 */
} MediaSlimErrorCode;

/**
 * @brief 获取错误码的可读字符串。
 * @param code 错误码。
 * @return 静态字符串，调用方无需释放。
 */
const char *MediaSlim_GetErrorCodeString(MediaSlimErrorCode code);

/* ========================================================================== */
/* 基础枚举                                                                    */
/* ========================================================================== */

/**
 * @brief 媒体类型，对应 JS 枚举 AVMediaType。
 */
typedef enum MediaSlimMediaType {
    MEDIA_SLIM_MEDIA_TYPE_AUDIO = 0, /**< 音频。 */
    MEDIA_SLIM_MEDIA_TYPE_VIDEO = 1  /**< 视频。 */
} MediaSlimMediaType;

/**
 * @brief 可配置的音视频编码类型，对应 JS 枚举 AVCodecType。
 *
 * JS 侧取值为字符串（'audio/amr-wb' / 'audio/mpeg' / 'audio/mp4a-latm'），C 侧使用枚举，
 * 在NDK侧开放视频相关的协议： H.264
 */
typedef enum MediaSlimCodecMimeType {
    MEDIA_SLIM_CODEC_AUDIO_AMR_WB = 0x0000, /**< 'audio/amr-wb' */
    MEDIA_SLIM_CODEC_AUDIO_MP3 = 0x0001,    /**< 'audio/mpeg' */
    MEDIA_SLIM_CODEC_AUDIO_AAC_LC = 0x0002, /**< 'audio/mp4a-latm' */
    MEDIA_SLIM_CODEC_VIDEO_AVC = 0x0100     /**< 'video/avc' */
} MediaSlimCodecType;

/**
 * @brief 可配置封装格式，对应 JS 枚举 AVContainerFormatType。
 *
 * JS 侧取值为字符串（'audio/amr-wb' / 'audio/mpeg' / 'video/mp4'），
 * C 侧使用枚举，可通过 MediaSlim_GetContainerFormatString() 获取原始字符串值。
 */
typedef enum MediaSlimContainerFormat {
    MEDIA_SLIM_CONTAINER_AUDIO_AMR = 0, /**< 'audio/amr-wb' */
    MEDIA_SLIM_CONTAINER_AUDIO_MP3 = 1, /**< 'audio/mpeg' */
    MEDIA_SLIM_CONTAINER_VIDEO_MP4 = 2  /**< 'video/mp4' */
} MediaSlimContainerFormat;

/**
 * @brief 视频分辨率，对应 JS 接口 AVResolution。
 */
typedef struct MediaSlimResolution {
    uint32_t width;  /**< 视频宽度，单位：像素，取值范围：正整数。 */
    uint32_t height; /**< 视频高度，单位：像素，取值范围：正整数。 */
} MediaSlimResolution;


/**
 * @brief 音频采集及编码参数，对应 JS 接口 AudioCodecProfile。
 */
typedef struct MediaSlimAudioCodecProfile {
    MediaSlimCodecType codecProtocol;  /**< 音频编码协议。 */
    uint32_t codecBitRate;             /**< 编码输出码率，单位 bit/s。 */
    uint32_t sampleRate;               /**< 采样率，单位 Hz。 */
    uint32_t channels;                 /**< 声道数。 */
} MediaSlimAudioCodecProfile;

/**
 * @brief 视频采集参数，对应 JS 接口 VideoCaptureProfile（暂不对外开放）。
 */
typedef struct MediaSlimVideoCodecProfile {
    MediaSlimCodecType codecProtocol;  /**< 视频编码协议。 */
    uint32_t codecBitRate;             /**< 视频编码输出码率，单位 bit/s。 */
    uint32_t frameRate;                /**< 采集帧率，单位 fps，取值范围 [1, 60]。 */
    MediaSlimResolution resolution;    /**< 视频分辨率。 */
} MediaSlimVideoCodecProfile;

/**
 * @brief 媒体元数据项键，对应 JS 枚举 AVMetadataItemKey。
 */
#define MEDIA_SLIM_KEY_MIME_TYPE          "mime_type"
#define MEDIA_SLIM_KEY_MEDIA_DURATION     "media_duration"
#define MEDIA_SLIM_KEY_MEDIA_BITRATE      "media_bitrate"
#define MEDIA_SLIM_KEY_CREATION_DATE      "creation_date"
#define MEDIA_SLIM_KEY_CREATION_LOCATION  "creation_location"
#define MEDIA_SLIM_KEY_VIDEO_RESOLUTION   "video_resolution"
#define MEDIA_SLIM_KEY_VIDEO_ROTATION     "video_rotation"
#define MEDIA_SLIM_KEY_VIDEO_WIDTH        "video_width"
#define MEDIA_SLIM_KEY_VIDEO_HEIGHT       "video_height"
#define MEDIA_SLIM_KEY_VIDEO_FRAME_RATE   "video_frame_rate"
#define MEDIA_SLIM_KEY_VIDEO_CODEC_NAME   "video_codec_name"
#define MEDIA_SLIM_KEY_AUDIO_SAMPLE_RATE  "audio_sample_rate"
#define MEDIA_SLIM_KEY_AUDIO_CHANNELS     "audio_channels"
#define MEDIA_SLIM_KEY_AUDIO_CODEC_NAME   "audio_codec_name"

/**
 * @brief 字符串回调，对应 AsyncCallback<string>。
 */
typedef void (*MediaSlimStringCallback)(const char *value, void *userData);

/**
 * @brief 布尔事件回调，对应 Callback<boolean>（缓冲状态、音频焦点等）。
 */
typedef void (*MediaSlimBoolCallback)(bool value, void *userData);


/**
 * @brief 布尔事件回调，对应 Callback<number>（进度跳变）。
 */
typedef void (*MediaSlimUInt32Callback)(uint32_t value, void *userData);

/**
 * @brief 错误事件回调，对应 ErrorCallback。
 * @param code 错误码。
 * @param message 错误描述。
 * @param userData 用户上下文。
 */
typedef void (*MediaSlim_ErrorCallback)(MediaSlimErrorCode code, const char *message, void *userData);

#ifdef __cplusplus
}
#endif

#endif /* MEDIA_SLIM_COMMON_H */
